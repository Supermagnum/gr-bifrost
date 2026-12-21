// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_SUPERFRAMEPARSER_HPP
#define GNURADIO4_SLEIPNIR_SUPERFRAMEPARSER_HPP

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/BlockRegistry.hpp>
#include <gnuradio-4.0/Message.hpp>
#include <gnuradio-4.0/Port.hpp>
#include <gnuradio-4.0/Tensor.hpp>
#include <gnuradio-4.0/annotated.hpp>
#include <gnuradio-4.0/sleipnir/detail/CryptoHelpers.hpp>
#include <gnuradio-4.0/sleipnir/detail/FrameSync.hpp>
#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>
#include <gnuradio-4.0/sleipnir/detail/TextFrameFormat.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace gnuradio4::sleipnir {

GR_REGISTER_BLOCK(gnuradio4::sleipnir::SuperframeParser)

/**
 * SuperframeParser — pure message-to-message block (no stream ports).
 *
 * Input  (ldpc_decoded_in): gr::Message with pdu_bytes (48-byte-aligned voice/sync
 *                           payloads, optional 64-byte auth prefix, optional TEXT trailer).
 * Output (opus_frames_out): recovered Opus data (voice frames).
 * Output (status_out): fer (float), frame_errors, total_frames, sync_detected,
 *                      signature_valid.
 * Output (text_frame_out): emits one message per appended 64-byte TEXT frame chunk.
 *
 * Frame error rate tracking:
 *   frame_error_count       — cumulative count of frames that failed to decode
 *   total_frames_received   — cumulative count of all frames processed
 *   FER = frame_error_count / total_frames_received
 */
struct SuperframeParser : gr::Block<SuperframeParser> {
    using Description = gr::Doc<"Parse superframe PDU (N x 48 bytes) into Opus PDU and status.">;

    gr::MsgPortIn  ldpc_decoded_in{};
    gr::MsgPortOut opus_frames_out{};
    gr::MsgPortOut status_out{};
    gr::MsgPortOut text_frame_out{};

    gr::Annotated<std::string,             "local_callsign",       gr::Doc<"This station callsign">>                     local_callsign       = std::string("N0CALL");
    gr::Annotated<bool,                    "require_signatures",   gr::Doc<"Reject superframes without valid signatures">> require_signatures   = false;
    gr::Annotated<bool,                    "enable_sync_detection", gr::Doc<"Look for sync frames and update sync state">> enable_sync_detection = true;
    gr::Annotated<gr::Tensor<std::uint8_t>,"mac_key",              gr::Doc<"32-byte MAC key (empty = no MAC check)">>    mac_key              = gr::Tensor<std::uint8_t>{};
    gr::Annotated<std::string,             "public_key_store_path", gr::Doc<"Directory of {callsign}.pem public keys">> public_key_store_path = std::string("");

    // Read-only counters exposed as reflected settings for FER monitoring.
    gr::Annotated<gr::Size_t, "frame_error_count",      gr::Doc<"Cumulative frame error count">>     frame_error_count     = gr::Size_t{0U};
    gr::Annotated<gr::Size_t, "total_frames_received",  gr::Doc<"Cumulative total frames received">> total_frames_received = gr::Size_t{0U};

    GR_MAKE_REFLECTABLE(SuperframeParser, ldpc_decoded_in, opus_frames_out, status_out, text_frame_out,
                        local_callsign, require_signatures, enable_sync_detection, mac_key,
                        public_key_store_path, frame_error_count, total_frames_received);

    bool                      _sync_detected{false};
    bool                      _locked{false};
    bool                      _signature_valid{false};
    int                       _consecutive_losses{0};
    std::vector<std::uint8_t> _rx_buf{};

    void publishOpusFrames(std::vector<std::uint8_t> payload) noexcept
    {
        gr::property_map body;
        body[gr::convert_string_domain(std::string_view("pdu_bytes"))]
            = gr::pmt::Value(gr::Tensor<std::uint8_t>(std::move(payload)));
        gr::Message msg;
        msg.cmd  = gr::message::Command::Notify;
        msg.data = std::move(body);
        auto w = opus_frames_out.streamWriter().template reserve<gr::SpanReleasePolicy::ProcessAll>(1UZ);
        w[0]   = std::move(msg);
        w.publish(1UZ);
    }

    void publishStatus(float fer, gr::Size_t errors, gr::Size_t total, bool sync, bool signature_valid) noexcept
    {
        gr::property_map body;
        body[gr::convert_string_domain(std::string_view("fer"))]             = gr::pmt::Value(fer);
        body[gr::convert_string_domain(std::string_view("frame_errors"))]    = gr::pmt::Value(errors);
        body[gr::convert_string_domain(std::string_view("total_frames"))]    = gr::pmt::Value(total);
        body[gr::convert_string_domain(std::string_view("sync_detected"))]   = gr::pmt::Value(sync);
        body[gr::convert_string_domain(std::string_view("signature_valid"))] = gr::pmt::Value(signature_valid);
        gr::Message msg;
        msg.cmd  = gr::message::Command::Notify;
        msg.data = std::move(body);
        auto w = status_out.streamWriter().template reserve<gr::SpanReleasePolicy::ProcessAll>(1UZ);
        w[0]   = std::move(msg);
        w.publish(1UZ);
    }

    void publishTextFrame(std::array<std::uint8_t, detail::TEXT_FRAME_SIZE> frm) noexcept
    {
        gr::property_map body;
        body[gr::convert_string_domain(std::string_view("pdu_bytes"))]
            = gr::pmt::Value(gr::Tensor<std::uint8_t>(std::vector<std::uint8_t>(frm.begin(), frm.end())));
        gr::Message msg;
        msg.cmd  = gr::message::Command::Notify;
        msg.data = std::move(body);
        auto w = text_frame_out.streamWriter().template reserve<gr::SpanReleasePolicy::ProcessAll>(1UZ);
        w[0]   = std::move(msg);
        w.publish(1UZ);
    }

    // Called directly in tests and via processMessages in production.
    void handleLdpcDecodedPdu(gr::Message msg) noexcept
    {
        if (!msg.data.has_value()) {
            return;
        }
        const auto& body = msg.data.value();
        const auto  key  = gr::convert_string_domain(std::string_view("pdu_bytes"));
        const auto  it   = body.find(key);
        if (it == body.end()) {
            return;
        }
        const auto* tensor = it->second.get_if<gr::Tensor<std::uint8_t>>();
        if (tensor == nullptr) {
            return;
        }

        std::span<const std::uint8_t> raw(tensor->data(), tensor->size());

        std::span<const std::uint8_t> voice_part{};
        std::span<const std::uint8_t> text_part{};
        detail::split_voice_and_text_trailer(raw, &voice_part, &text_part);

        const std::size_t frame_sz = detail::VOICE_FRAME_SIZE; // 48

        if (voice_part.empty() && _rx_buf.empty()) {
            return;
        }

        _rx_buf.insert(_rx_buf.end(), voice_part.begin(), voice_part.end());

        std::vector<std::uint8_t> opus_out;
        opus_out.reserve((_rx_buf.size() / frame_sz + 1UZ) * detail::OPUS_STORED_BYTES);

        std::size_t errors_this_call = 0UZ;
        bool        sync_this_call   = false;
        std::size_t cursor           = 0UZ;

        auto realign = [&]() {
            if (!enable_sync_detection) {
                _locked = true;
                return;
            }
            const auto window = std::span<const std::uint8_t>(_rx_buf).subspan(cursor);
            const auto hit    = detail::correlateSyncWord(window);
            if (hit.has_value()) {
                cursor += *hit;
                _locked             = true;
                _consecutive_losses = 0;
                return;
            }
            // Already-aligned voice PDUs without a sync frame still acquire.
            if (window.size() >= frame_sz && window[0] == detail::FRAME_TYPE_VOICE
                && (window.size() % frame_sz) == 0UZ) {
                _locked             = true;
                _consecutive_losses = 0;
            }
            // Frame 0 (64-byte auth) is the documented sync marker when signing is enabled.
            if (detail::looksLikeSignedSuperframe(window)) {
                _locked             = true;
                _consecutive_losses = 0;
            }
        };

        if (!_locked) {
            realign();
        }

        while (cursor < _rx_buf.size()) {
            const auto remaining = std::span<const std::uint8_t>(_rx_buf).subspan(cursor);

            if (detail::looksLikeSignedSuperframe(remaining)) {
                const auto auth  = remaining.first(detail::AUTH_FRAME_SIZE);
                const auto voice = detail::signedSuperframeVoiceBytes(remaining);
                const std::string sender = voice.size() >= detail::VOICE_FRAME_SIZE
                    ? detail::extractCallsignMarker(voice.first(detail::VOICE_FRAME_SIZE))
                    : std::string{};
                const bool valid = detail::verifyAuthFrame(
                    auth, voice,
                    std::string_view(static_cast<std::string>(public_key_store_path)),
                    sender);
                _signature_valid    = valid;
                sync_this_call      = true;
                _sync_detected      = true;
                _locked             = true;
                _consecutive_losses = 0;
                ++total_frames_received; // auth frame

                const bool accept = (!require_signatures) || valid;
                if (!accept) {
                    frame_error_count = static_cast<gr::Size_t>(
                        static_cast<std::size_t>(frame_error_count) + detail::VOICE_FRAMES_PER_SF);
                    errors_this_call += detail::VOICE_FRAMES_PER_SF;
                    total_frames_received = static_cast<gr::Size_t>(
                        static_cast<std::size_t>(total_frames_received) + detail::VOICE_FRAMES_PER_SF);
                    cursor += detail::SIGNED_SUPERFRAME_SIZE;
                    continue;
                }

                for (std::size_t f = 0UZ; f < detail::VOICE_FRAMES_PER_SF; ++f) {
                    const auto frame = voice.subspan(f * frame_sz, frame_sz);
                    ++total_frames_received;
                    if (frame[0] != detail::FRAME_TYPE_VOICE || !detail::checkFrameCrc(frame)) {
                        ++frame_error_count;
                        ++errors_this_call;
                        continue;
                    }
                    for (std::size_t b = 1UZ; b <= detail::OPUS_STORED_BYTES; ++b) {
                        opus_out.push_back(frame[b]);
                    }
                }
                cursor += detail::SIGNED_SUPERFRAME_SIZE;
                continue;
            }

            if (require_signatures) {
                // Unsigned or incomplete signed traffic is rejected when signatures are required.
                if (remaining.size() >= detail::SIGNED_SUPERFRAME_SIZE) {
                    _signature_valid = false;
                    ++frame_error_count;
                    ++errors_this_call;
                    ++total_frames_received;
                    cursor += frame_sz;
                    continue;
                }
                break;
            }

            if (cursor + frame_sz > _rx_buf.size()) {
                break;
            }

            std::span<const std::uint8_t> frame(_rx_buf.data() + cursor, frame_sz);

            if (enable_sync_detection && (detail::isSyncFrame(frame) || detail::syncWordMatch(frame))
                && detail::checkFrameCrc(frame)) {
                sync_this_call      = true;
                _sync_detected      = true;
                _locked             = true;
                _consecutive_losses = 0;
                ++total_frames_received;
                cursor += frame_sz;
                continue;
            }

            if (!_locked && enable_sync_detection) {
                ++cursor;
                realign();
                continue;
            }

            ++total_frames_received;

            if (frame[0] != detail::FRAME_TYPE_VOICE || !detail::checkFrameCrc(frame)) {
                ++frame_error_count;
                ++errors_this_call;
                ++_consecutive_losses;
                cursor += frame_sz;
                if (_consecutive_losses >= detail::kResyncAfterLosses) {
                    _locked = false;
                    realign();
                }
                continue;
            }

            _consecutive_losses = 0;
            _locked             = true;
            for (std::size_t b = 1UZ; b <= detail::OPUS_STORED_BYTES; ++b) {
                opus_out.push_back(frame[b]);
            }
            cursor += frame_sz;
        }

        if (cursor > 0UZ) {
            _rx_buf.erase(_rx_buf.begin(), _rx_buf.begin() + static_cast<std::ptrdiff_t>(cursor));
        }
        const bool maybe_partial_signed = !_rx_buf.empty() && ((_rx_buf.size() % frame_sz) != 0UZ);
        if (!maybe_partial_signed) {
            if (!_locked && _rx_buf.size() > detail::kSyncWordBytes - 1UZ) {
                _rx_buf.erase(_rx_buf.begin(),
                              _rx_buf.end() - static_cast<std::ptrdiff_t>(detail::kSyncWordBytes - 1UZ));
            } else if (_locked && _rx_buf.size() > 8UZ * frame_sz) {
                _rx_buf.erase(_rx_buf.begin(),
                              _rx_buf.begin() + static_cast<std::ptrdiff_t>(_rx_buf.size() - 8UZ * frame_sz));
            }
        }

        const float fer = (static_cast<gr::Size_t>(total_frames_received) > gr::Size_t{0U})
            ? static_cast<float>(static_cast<gr::Size_t>(frame_error_count))
                / static_cast<float>(static_cast<gr::Size_t>(total_frames_received))
            : 0.0F;

        publishStatus(fer,
                      static_cast<gr::Size_t>(frame_error_count),
                      static_cast<gr::Size_t>(total_frames_received),
                      sync_this_call || _sync_detected,
                      _signature_valid);

        if (!opus_out.empty()) {
            publishOpusFrames(std::move(opus_out));
        }

        if (!text_part.empty() && text_part.size() % detail::TEXT_FRAME_SIZE == 0UZ) {
            const std::size_t n_tf = text_part.size() / detail::TEXT_FRAME_SIZE;
            for (std::size_t ti = 0UZ; ti < n_tf; ++ti) {
                std::span<const std::uint8_t> blk = text_part.subspan(ti * detail::TEXT_FRAME_SIZE, detail::TEXT_FRAME_SIZE);
                std::array<std::uint8_t, detail::TEXT_FRAME_SIZE> arr{};
                std::memcpy(arr.data(), blk.data(), detail::TEXT_FRAME_SIZE);
                publishTextFrame(arr);
            }
        }
    }

    void processMessages(gr::MsgPortIn& /*port*/, gr::Message msg) noexcept
    {
        handleLdpcDecodedPdu(std::move(msg));
    }
};

} // namespace gnuradio4::sleipnir

#endif
