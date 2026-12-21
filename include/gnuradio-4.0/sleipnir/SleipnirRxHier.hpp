// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_SLEIPNIRXHIER_HPP
#define GNURADIO4_SLEIPNIR_SLEIPNIRXHIER_HPP

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/BlockRegistry.hpp>
#include <gnuradio-4.0/Message.hpp>
#include <gnuradio-4.0/Port.hpp>
#include <gnuradio-4.0/Tensor.hpp>
#include <gnuradio-4.0/annotated.hpp>
#include <gnuradio-4.0/sleipnir/detail/CryptoHelpers.hpp>
#include <gnuradio-4.0/sleipnir/detail/FrameSync.hpp>
#include <gnuradio-4.0/sleipnir/detail/LdpcSuperframe.hpp>
#include <gnuradio-4.0/sleipnir/detail/OpusVoiceCodec.hpp>
#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gnuradio4::sleipnir {

GR_REGISTER_BLOCK(gnuradio4::sleipnir::SleipnirRxHier)

/**
 * SleipnirRxHier — message-in, stream-out hierarchical RX block.
 *
 * Message in:  ldpc_decoded_in — carries either:
 *              pdu_llrs Tensor<float> of QPSK soft bits (production path), or
 *              pdu_bytes Tensor<uint8_t> of already LDPC-decoded frames, or
 *              LDPC-coded bytes which are converted to hard LLRs only for
 *              local loopback tests. Soft LLRs are the decoder input.
 * Message out: status_out — per-superframe status (fer, frame_errors,
 *              total_frames, sync_detected).
 * Stream out:  float32 audio samples.  Silence (0.0f) is output when no
 *              valid frame is available; decoded Opus PCM otherwise.
 */
struct SleipnirRxHier : gr::Block<SleipnirRxHier, gr::NoTagPropagation> {
    using Description = gr::Doc<"Receive LDPC-decoded superframe PDU, Opus-decode, emit float32 audio and status.">;

    gr::PortOut<float> out{};
    gr::MsgPortIn      ldpc_decoded_in{};
    gr::MsgPortOut     status_out{};

    gr::Annotated<std::string,              "local_callsign",       gr::Doc<"This station callsign">>                  local_callsign       = std::string("N0CALL");
    gr::Annotated<bool,                     "require_signatures",   gr::Doc<"Reject unsigned superframes">>            require_signatures   = false;
    gr::Annotated<gr::Tensor<std::uint8_t>, "mac_key",              gr::Doc<"32-byte MAC key (empty = no check)">>    mac_key              = gr::Tensor<std::uint8_t>{};
    gr::Annotated<std::string,              "public_key_store_path", gr::Doc<"Directory of {callsign}.pem public keys">> public_key_store_path = std::string("");
    gr::Annotated<bool,                     "enable_ldpc",          gr::Doc<"Soft-decode LDPC when LLRs or coded bytes arrive">> enable_ldpc = true;
    gr::Annotated<int,                      "ldpc_max_iterations",  gr::Doc<"LDPC decoder max iterations">>            ldpc_max_iterations  = detail::kLdpcDefaultMaxIterations;

    GR_MAKE_REFLECTABLE(SleipnirRxHier, out, ldpc_decoded_in, status_out,
                        local_callsign, require_signatures, mac_key, public_key_store_path,
                        enable_ldpc, ldpc_max_iterations);

    std::vector<float>         _audio_buf{};
    std::size_t                _audio_read{0UZ};
    gr::Size_t                 _frame_error_count{0U};
    gr::Size_t                 _total_frames_received{0U};
    bool                       _sync_detected{false};
    bool                       _has_audio{false};
    bool                       _locked{false};
    bool                       _signature_valid{false};
    int                        _consecutive_losses{0};
    std::vector<std::uint8_t>  _rx_buf{};
    detail::OpusVoiceDecoder   _decoder{};
    detail::SuperframeLdpcCodec _ldpc{};

    void start() noexcept
    {
        _decoder.reset();
        _audio_buf.reserve(64UZ * static_cast<std::size_t>(detail::kOpusFrameSamples));
    }

    void stop() noexcept { _decoder.reset(); }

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

    std::span<float> appendFrameSlot() noexcept
    {
        const std::size_t old = _audio_buf.size();
        _audio_buf.resize(old + static_cast<std::size_t>(detail::kOpusFrameSamples));
        return std::span<float>(_audio_buf.data() + old, static_cast<std::size_t>(detail::kOpusFrameSamples));
    }

    void appendDecodedFrame(std::span<const std::uint8_t> opus_bytes) noexcept
    {
        // decodeFrame conceals into the same slot when the packet is unusable,
        // so a failed decode must not run PLC a second time.
        if (_decoder.decodeFrame(opus_bytes, appendFrameSlot())) {
            _has_audio = true;
        }
    }

    void appendPlcFrame() noexcept
    {
        if (_decoder.conceal(appendFrameSlot())) {
            _has_audio = true;
        }
    }

    // Called directly in tests and by the scheduler when messages arrive.
    void handleLdpcDecodedPdu(gr::Message msg) noexcept
    {
        if (!msg.data.has_value()) {
            return;
        }
        const auto& body = msg.data.value();
        std::vector<std::uint8_t> decoded_frames;
        const auto llr_key = gr::convert_string_domain(std::string_view("pdu_llrs"));
        const auto llr_it  = body.find(llr_key);
        if (enable_ldpc && llr_it != body.end()) {
            const auto* llr_tensor = llr_it->second.get_if<gr::Tensor<float>>();
            if (llr_tensor == nullptr) {
                return;
            }
            const std::span<const float> llrs(llr_tensor->data(), llr_tensor->size());
            const bool signed_hint = detail::looksLikeCodedSignedSuperframeLlrs(llrs.size());
            auto dec = detail::ldpcDecodeSuperframeLlrs(
                llrs, signed_hint, _ldpc, static_cast<int>(ldpc_max_iterations));
            decoded_frames = std::move(dec.frames);
        } else {
            const auto  key  = gr::convert_string_domain(std::string_view("pdu_bytes"));
            const auto  it   = body.find(key);
            if (it == body.end()) {
                return;
            }
            const auto* tensor = it->second.get_if<gr::Tensor<std::uint8_t>>();
            if (tensor == nullptr) {
                return;
            }
            std::span<const std::uint8_t> raw_in(tensor->data(), tensor->size());
            bool ldpc_coded_flag = false;
            const auto coded_key = gr::convert_string_domain(std::string_view("ldpc_coded"));
            const auto coded_it  = body.find(coded_key);
            if (coded_it != body.end()) {
                if (const auto* flag = coded_it->second.get_if<bool>()) {
                    ldpc_coded_flag = *flag;
                }
            }
            const std::size_t coded_unsigned_sync =
                (1UZ + detail::VOICE_FRAMES_PER_SF) * detail::kLdpcVoiceCodedBytes;
            const std::size_t coded_unsigned_nosync =
                detail::VOICE_FRAMES_PER_SF * detail::kLdpcVoiceCodedBytes;
            const std::size_t coded_signed_size =
                detail::kLdpcAuth64CodedBytes
                + detail::VOICE_FRAMES_PER_SF * detail::kLdpcVoiceCodedBytes;
            const bool coded_unsigned = raw_in.size() == coded_unsigned_sync
                || raw_in.size() == coded_unsigned_nosync;
            const bool coded_signed = raw_in.size() == coded_signed_size;
            if (enable_ldpc && (ldpc_coded_flag || coded_unsigned || coded_signed)) {
                auto hard = detail::bytesToHardLlrs(raw_in, raw_in.size() * 8UZ);
                auto dec = detail::ldpcDecodeSuperframeLlrs(
                    hard, coded_signed || (ldpc_coded_flag && detail::looksLikeCodedSignedSuperframeBytes(raw_in.size())),
                    _ldpc, static_cast<int>(ldpc_max_iterations));
                decoded_frames = std::move(dec.frames);
            } else {
                decoded_frames.assign(raw_in.begin(), raw_in.end());
            }
        }

        std::span<const std::uint8_t> raw(decoded_frames.data(), decoded_frames.size());
        const std::size_t frame_sz = detail::VOICE_FRAME_SIZE;
        if (raw.empty() && _rx_buf.empty()) {
            return;
        }

        _rx_buf.insert(_rx_buf.end(), raw.begin(), raw.end());

        std::size_t errors = 0UZ;
        bool        sync   = false;
        std::size_t cursor = 0UZ;

        auto realign = [&]() {
            const auto window = std::span<const std::uint8_t>(_rx_buf).subspan(cursor);
            const auto hit    = detail::correlateSyncWord(window);
            if (hit.has_value()) {
                cursor += *hit;
                _locked             = true;
                _consecutive_losses = 0;
                return;
            }
            if (window.size() >= frame_sz && window[0] == detail::FRAME_TYPE_VOICE
                && (window.size() % frame_sz) == 0UZ) {
                _locked             = true;
                _consecutive_losses = 0;
            }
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
                sync                = true;
                _sync_detected      = true;
                _locked             = true;
                _consecutive_losses = 0;
                ++_total_frames_received; // auth frame

                const bool accept = (!require_signatures) || valid;
                if (!accept) {
                    _frame_error_count = static_cast<gr::Size_t>(
                        static_cast<std::size_t>(_frame_error_count) + detail::VOICE_FRAMES_PER_SF);
                    errors += detail::VOICE_FRAMES_PER_SF;
                    _total_frames_received = static_cast<gr::Size_t>(
                        static_cast<std::size_t>(_total_frames_received) + detail::VOICE_FRAMES_PER_SF);
                    cursor += detail::SIGNED_SUPERFRAME_SIZE;
                    continue;
                }

                for (std::size_t f = 0UZ; f < detail::VOICE_FRAMES_PER_SF; ++f) {
                    const auto frame = voice.subspan(f * frame_sz, frame_sz);
                    ++_total_frames_received;
                    if (frame[0] != detail::FRAME_TYPE_VOICE || !detail::checkFrameCrc(frame)) {
                        ++_frame_error_count;
                        ++errors;
                        appendPlcFrame();
                        continue;
                    }
                    appendDecodedFrame(frame.subspan(1UZ, detail::OPUS_STORED_BYTES));
                }
                cursor += detail::SIGNED_SUPERFRAME_SIZE;
                continue;
            }

            if (require_signatures) {
                _signature_valid = false;
                if (remaining.size() >= frame_sz) {
                    ++_frame_error_count;
                    ++errors;
                    ++_total_frames_received;
                    cursor += frame_sz;
                    continue;
                }
                break;
            }

            if (cursor + frame_sz > _rx_buf.size()) {
                break;
            }

            std::span<const std::uint8_t> frame(_rx_buf.data() + cursor, frame_sz);

            if ((detail::isSyncFrame(frame) || detail::syncWordMatch(frame)) && detail::checkFrameCrc(frame)) {
                sync                = true;
                _sync_detected      = true;
                _locked             = true;
                _consecutive_losses = 0;
                ++_total_frames_received;
                cursor += frame_sz;
                continue;
            }

            if (!_locked) {
                ++cursor;
                realign();
                continue;
            }

            ++_total_frames_received;

            if (frame[0] != detail::FRAME_TYPE_VOICE || !detail::checkFrameCrc(frame)) {
                ++_frame_error_count;
                ++errors;
                ++_consecutive_losses;
                appendPlcFrame();
                cursor += frame_sz;
                if (_consecutive_losses >= detail::kResyncAfterLosses) {
                    _locked = false;
                    realign();
                }
                continue;
            }

            _consecutive_losses = 0;
            appendDecodedFrame(frame.subspan(1UZ, detail::OPUS_STORED_BYTES));
            cursor += frame_sz;
        }

        if (cursor > 0UZ) {
            _rx_buf.erase(_rx_buf.begin(), _rx_buf.begin() + static_cast<std::ptrdiff_t>(cursor));
        }
        const bool maybe_partial_signed = !_rx_buf.empty() && ((_rx_buf.size() % frame_sz) != 0UZ);
        if (!maybe_partial_signed && !_locked && _rx_buf.size() > detail::kSyncWordBytes - 1UZ) {
            _rx_buf.erase(_rx_buf.begin(),
                          _rx_buf.end() - static_cast<std::ptrdiff_t>(detail::kSyncWordBytes - 1UZ));
        }

        const float fer = (_total_frames_received > gr::Size_t{0U})
            ? static_cast<float>(_frame_error_count)
                / static_cast<float>(static_cast<std::size_t>(_total_frames_received))
            : 0.0F;

        publishStatus(fer, _frame_error_count, _total_frames_received, sync || _sync_detected, _signature_valid);
        (void)errors;
    }

    void processMessages(gr::MsgPortIn& /*port*/, gr::Message msg) noexcept
    {
        handleLdpcDecodedPdu(std::move(msg));
    }

    [[nodiscard]] std::size_t availableAudio() const noexcept
    {
        return (_audio_buf.size() > _audio_read) ? (_audio_buf.size() - _audio_read) : 0UZ;
    }

    [[nodiscard]] gr::work::Status processBulk(gr::OutputSpanLike auto& output) noexcept
    {
        const std::size_t n     = output.size();
        const std::size_t avail = availableAudio();
        if (avail >= n) {
            std::copy(_audio_buf.begin() + static_cast<std::ptrdiff_t>(_audio_read),
                      _audio_buf.begin() + static_cast<std::ptrdiff_t>(_audio_read + n),
                      output.begin());
            _audio_read += n;
        } else {
            if (avail > 0UZ) {
                std::copy(_audio_buf.begin() + static_cast<std::ptrdiff_t>(_audio_read),
                          _audio_buf.end(),
                          output.begin());
            }
            std::fill(output.begin() + static_cast<std::ptrdiff_t>(avail),
                      output.begin() + static_cast<std::ptrdiff_t>(n), 0.0F);
            _audio_read = _audio_buf.size();
        }
        if (_audio_read > 0UZ && _audio_read == _audio_buf.size()) {
            _audio_buf.clear();
            _audio_read = 0UZ;
        } else if (_audio_read > 4096UZ) {
            _audio_buf.erase(_audio_buf.begin(),
                             _audio_buf.begin() + static_cast<std::ptrdiff_t>(_audio_read));
            _audio_read = 0UZ;
        }
        output.publish(n);
        return gr::work::Status::OK;
    }
};

} // namespace gnuradio4::sleipnir

#endif
