// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_BIFROST_BIFROSTTXHIER_HPP
#define GNURADIO4_BIFROST_BIFROSTTXHIER_HPP

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/BlockRegistry.hpp>
#include <gnuradio-4.0/Message.hpp>
#include <gnuradio-4.0/Port.hpp>
#include <gnuradio-4.0/Tensor.hpp>
#include <gnuradio-4.0/annotated.hpp>
#include <gnuradio-4.0/bifrost/detail/CryptoHelpers.hpp>
#include <gnuradio-4.0/bifrost/detail/LdpcSuperframe.hpp>
#include <gnuradio-4.0/bifrost/detail/OpusVoiceCodec.hpp>
#include <gnuradio-4.0/bifrost/detail/BifrostFrameFormat.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gnuradio4::bifrost {

GR_REGISTER_BLOCK(gnuradio4::bifrost::BifrostTxHier)

/**
 * BifrostTxHier — stream-in, message-out hierarchical TX block.
 *
 * Stream in:    float32 audio samples (one at a time via processBulk).
 * Message out:  control_out — each message carries a pdu_bytes Tensor<uint8_t>
 *               of the LDPC-coded superframe once a full superframe has
 *               been accumulated. Voice/sync frames use ldpc_voice_576_384
 *               (48 info bytes -> 72 coded bytes). A 64-byte auth frame uses
 *               ldpc_auth_1536_512 (64 -> 192 coded bytes).
 *
 * Each voice frame is 40 ms of 48 kHz audio (1920 samples), encoded with Opus
 * CBR at 7800 bit/s so the packet fits the existing 39 stored payload bytes.
 *
 * PTT: ptt_enable defaults false so the block still emits a full superframe
 * as soon as enough audio has arrived. When ptt_enable is true, a message
 * with key "ptt" and a bool value keys the transmitter. Key-down sends a
 * sync frame (when signing is off) and the first voice frame. Key-up
 * finishes the current superframe, then sends an auth frame if signing is
 * on, otherwise a sync frame as the end marker because the format has no
 * separate EOT frame, then stops.
 */
struct BifrostTxHier : gr::Block<BifrostTxHier, gr::NoTagPropagation> {
    using Description = gr::Doc<"Accumulate float32 audio, Opus-encode, assemble, LDPC-encode and emit coded superframe PDU.">;

    gr::PortIn<float> in{};
    gr::MsgPortIn     ptt_in{};
    gr::MsgPortOut    control_out{};

    gr::Annotated<std::string, "callsign",           gr::Doc<"Station callsign">>                                  callsign           = std::string("N0CALL");
    gr::Annotated<bool,        "enable_signing",      gr::Doc<"Prepend ECDSA auth frame (requires OpenSSL)">>      enable_signing     = false;
    gr::Annotated<std::string, "private_key_path",    gr::Doc<"Path to PEM private key">>                           private_key_path   = std::string("");
    gr::Annotated<int,         "frames_per_superframe", gr::Doc<"Number of voice frames per superframe">>          frames_per_superframe = 25;
    gr::Annotated<int,         "frame_duration_ms",   gr::Doc<"Voice frame duration in milliseconds">>             frame_duration_ms  = 40;
    gr::Annotated<int,         "voice_frame_bytes",   gr::Doc<"Voice frame byte count (Opus packet size)">>        voice_frame_bytes  = 48;
    gr::Annotated<int,         "frame_size_samples",  gr::Doc<"Audio samples per voice frame (0 = use default 1920)">> frame_size_samples = 1920;
    gr::Annotated<bool,        "enable_ldpc",         gr::Doc<"LDPC-encode assembled frames before emit">>           enable_ldpc        = true;
    gr::Annotated<bool,        "ptt_enable",          gr::Doc<"Require a PTT message before transmitting">>          ptt_enable         = false;

    GR_MAKE_REFLECTABLE(BifrostTxHier, in, ptt_in, control_out,
                        callsign, enable_signing, private_key_path,
                        frames_per_superframe, frame_duration_ms,
                        voice_frame_bytes, frame_size_samples, enable_ldpc, ptt_enable);

    std::vector<float>              _sample_buf{};
    std::uint32_t                   _superframe_counter{0U};
    detail::OpusVoiceEncoder        _encoder{};
    detail::SuperframeLdpcCodec     _ldpc{};
    bool                            _keyed{false};
    bool                            _finish_after_key_up{false};
    bool                            _sent_sync{false};
    bool                            _auth_sent_for_closed{false};
    std::size_t                     _voice_in_superframe{0UZ};
    int                             _voice_frame_num{0};
    std::vector<std::uint8_t>       _superframe_voice{};
    std::vector<std::uint8_t>       _closed_superframe_voice{};

    int effectiveFrameSizeSamples() const noexcept
    {
        const int fss = static_cast<int>(frame_size_samples);
        return (fss > 0) ? fss : detail::kOpusFrameSamples;
    }

    void start() noexcept
    {
        _encoder.reset();
        _keyed = false;
        _finish_after_key_up = false;
        _sent_sync = false;
        _auth_sent_for_closed = false;
        _voice_in_superframe = 0UZ;
        _voice_frame_num = 0;
        _sample_buf.clear();
        _superframe_voice.clear();
        _closed_superframe_voice.clear();
    }

    void stop() noexcept { _encoder.reset(); }

    void publishBytes(std::vector<std::uint8_t> bytes) noexcept
    {
        gr::property_map body;
        body[gr::convert_string_domain(std::string_view("pdu_bytes"))]
            = gr::pmt::Value(gr::Tensor<std::uint8_t>(std::move(bytes)));
        body[gr::convert_string_domain(std::string_view("ldpc_coded"))]
            = gr::pmt::Value(static_cast<bool>(enable_ldpc));
        gr::Message msg;
        msg.cmd  = gr::message::Command::Notify;
        msg.data = std::move(body);
        auto w = control_out.streamWriter().template reserve<gr::SpanReleasePolicy::ProcessAll>(1UZ);
        w[0]   = std::move(msg);
        w.publish(1UZ);
    }

    std::vector<std::uint8_t> maybeEncodeVoice(std::vector<std::uint8_t> frame) noexcept
    {
        if (!enable_ldpc) {
            return frame;
        }
        if (!_ldpc.ready) {
            _ldpc.load();
        }
        return detail::encodeVoiceOrSyncFrame(frame, _ldpc.voice);
    }

    void emitSyncFrame() noexcept
    {
        auto sync = detail::buildSyncFrame(_superframe_counter);
        publishBytes(maybeEncodeVoice(std::vector<std::uint8_t>(sync.begin(), sync.end())));
        _sent_sync = true;
    }

    std::size_t voiceLimit() const noexcept
    {
        return std::min(
            static_cast<std::size_t>(std::max(static_cast<int>(frames_per_superframe), 0)),
            detail::VOICE_FRAMES_PER_SF);
    }

    void emitAuthFrame(std::span<const std::uint8_t> voice_bytes) noexcept
    {
        const auto auth = detail::buildAuthFrame(
            voice_bytes,
            std::string_view(static_cast<std::string>(private_key_path)));
        if (enable_ldpc) {
            if (!_ldpc.ready) {
                _ldpc.load();
            }
            publishBytes(detail::ldpcEncodeBytes(auth, _ldpc.auth64));
        } else {
            publishBytes(std::vector<std::uint8_t>(auth.begin(), auth.end()));
        }
        _auth_sent_for_closed = true;
    }

    void emitVoiceFromPcm(std::span<const float> pcm) noexcept
    {
        std::vector<std::uint8_t> packet(detail::OPUS_BYTES_PER_FRAME, 0U);
        if (!_encoder.encodeFrame(pcm, packet)) {
            std::fill(packet.begin(), packet.end(), static_cast<std::uint8_t>(0));
        }
        auto frame = detail::buildVoiceFrame(packet, _voice_frame_num++);
        detail::embedCallsignMarker(frame, std::string_view(static_cast<std::string>(callsign)));
        _superframe_voice.insert(_superframe_voice.end(), frame.begin(), frame.end());
        publishBytes(maybeEncodeVoice(std::vector<std::uint8_t>(frame.begin(), frame.end())));
        ++_voice_in_superframe;
        if (_voice_in_superframe >= voiceLimit()) {
            _closed_superframe_voice = _superframe_voice;
            _superframe_voice.clear();
            _voice_in_superframe = 0UZ;
            _sent_sync = false;
            ++_superframe_counter;
            _auth_sent_for_closed = false;
            if (static_cast<bool>(enable_signing) && !_finish_after_key_up) {
                emitAuthFrame(std::span<const std::uint8_t>(_closed_superframe_voice));
            }
        }
    }

    void emitEndMarker() noexcept
    {
        if (enable_signing) {
            if (_auth_sent_for_closed) {
                return;
            }
            const auto& voice = !_superframe_voice.empty() ? _superframe_voice : _closed_superframe_voice;
            emitAuthFrame(std::span<const std::uint8_t>(voice));
            return;
        }
        // No separate EOT frame exists in the format. With signing off, a sync
        // frame is the end marker after the finished superframe.
        emitSyncFrame();
    }

    void processMessages(gr::MsgPortIn& /*port*/, gr::Message msg) noexcept
    {
        if (!msg.data.has_value()) {
            return;
        }
        const auto& body = msg.data.value();
        const auto key = gr::convert_string_domain(std::string_view("ptt"));
        const auto it = body.find(key);
        if (it == body.end()) {
            return;
        }
        const bool* keyed = it->second.get_if<bool>();
        if (keyed == nullptr) {
            return;
        }
        if (*keyed) {
            _keyed = true;
            _finish_after_key_up = false;
        } else if (_keyed) {
            _finish_after_key_up = true;
        }
    }

    void emitSuperframe() noexcept
    {
        const int         fps     = static_cast<int>(frames_per_superframe);
        const std::size_t fss     = static_cast<std::size_t>(effectiveFrameSizeSamples());
        const std::size_t nvoice  = std::min(static_cast<std::size_t>(std::max(fps, 0)),
                                            detail::VOICE_FRAMES_PER_SF);

        std::vector<std::uint8_t> opus_data_960(detail::VOICE_FRAMES_PER_SF * detail::OPUS_BYTES_PER_FRAME, 0U);
        std::vector<float>        frame_pcm(static_cast<std::size_t>(detail::kOpusFrameSamples), 0.0F);

        for (std::size_t f = 0UZ; f < nvoice; ++f) {
            std::fill(frame_pcm.begin(), frame_pcm.end(), 0.0F);
            const std::size_t sample_start = f * fss;
            const std::size_t copy_n =
                (sample_start < _sample_buf.size())
                    ? std::min({fss, _sample_buf.size() - sample_start,
                                static_cast<std::size_t>(detail::kOpusFrameSamples)})
                    : 0UZ;
            if (copy_n > 0UZ) {
                std::copy(_sample_buf.begin() + static_cast<std::ptrdiff_t>(sample_start),
                          _sample_buf.begin() + static_cast<std::ptrdiff_t>(sample_start + copy_n),
                          frame_pcm.begin());
            }
            std::span<std::uint8_t> packet(opus_data_960.data() + f * detail::OPUS_BYTES_PER_FRAME,
                                           detail::OPUS_BYTES_PER_FRAME);
            if (!_encoder.encodeFrame(std::span<const float>(frame_pcm), packet)) {
                std::fill(packet.begin(), packet.end(), static_cast<std::uint8_t>(0));
            }
        }

        // Sync frames are used when signing is disabled; signed Frame 0 is the
        // documented sync marker when enable_signing is true.
        const bool signing      = static_cast<bool>(enable_signing);
        const bool prepend_sync = signing == false;
        auto assembled = detail::assembleFrames(
            std::span<const std::uint8_t>(opus_data_960),
            std::string_view(static_cast<std::string>(callsign)),
            prepend_sync,
            _superframe_counter);

        if (signing) {
            const auto auth = detail::buildAuthFrame(
                std::span<const std::uint8_t>(assembled),
                std::string_view(static_cast<std::string>(private_key_path)));
            assembled.insert(assembled.begin(), auth.begin(), auth.end());
        }

        if (enable_ldpc) {
            assembled = detail::ldpcEncodeSuperframe(std::span<const std::uint8_t>(assembled), _ldpc);
        }

        ++_superframe_counter;

        gr::property_map body;
        body[gr::convert_string_domain(std::string_view("pdu_bytes"))]
            = gr::pmt::Value(gr::Tensor<std::uint8_t>(std::move(assembled)));
        body[gr::convert_string_domain(std::string_view("ldpc_coded"))]
            = gr::pmt::Value(static_cast<bool>(enable_ldpc));
        gr::Message msg;
        msg.cmd  = gr::message::Command::Notify;
        msg.data = std::move(body);
        auto w = control_out.streamWriter().template reserve<gr::SpanReleasePolicy::ProcessAll>(1UZ);
        w[0]   = std::move(msg);
        w.publish(1UZ);
    }

    [[nodiscard]] gr::work::Status processBulk(std::span<const float> input) noexcept
    {
        const int   fps = static_cast<int>(frames_per_superframe);
        const int   fss = effectiveFrameSizeSamples();
        const std::size_t required = static_cast<std::size_t>(std::max(fps, 0)) * static_cast<std::size_t>(std::max(fss, 0));
        if (required == 0UZ) {
            return gr::work::Status::OK;
        }

        if (!static_cast<bool>(ptt_enable)) {
            _sample_buf.insert(_sample_buf.end(), input.begin(), input.end());
            while (_sample_buf.size() >= required) {
                emitSuperframe();
                _sample_buf.erase(_sample_buf.begin(),
                                  _sample_buf.begin() + static_cast<std::ptrdiff_t>(required));
            }
            return gr::work::Status::OK;
        }

        if (!_keyed && !_finish_after_key_up) {
            return gr::work::Status::OK;
        }

        _sample_buf.insert(_sample_buf.end(), input.begin(), input.end());
        const std::size_t frame_samples = static_cast<std::size_t>(fss);
        while (_sample_buf.size() >= frame_samples) {
            if (!_sent_sync && !static_cast<bool>(enable_signing)) {
                emitSyncFrame();
            }
            std::vector<float> pcm(frame_samples, 0.0F);
            const std::size_t copy_n = std::min(frame_samples, static_cast<std::size_t>(detail::kOpusFrameSamples));
            std::copy_n(_sample_buf.begin(), copy_n, pcm.begin());
            emitVoiceFromPcm(pcm);
            _sample_buf.erase(_sample_buf.begin(),
                              _sample_buf.begin() + static_cast<std::ptrdiff_t>(frame_samples));
            if (_finish_after_key_up && _voice_in_superframe == 0UZ) {
                break;
            }
        }

        if (_finish_after_key_up) {
            std::vector<float> silence(frame_samples, 0.0F);
            while (_voice_in_superframe != 0UZ) {
                emitVoiceFromPcm(silence);
            }
            emitEndMarker();
            _keyed = false;
            _finish_after_key_up = false;
            _sent_sync = false;
            _sample_buf.clear();
            _superframe_voice.clear();
        }

        return gr::work::Status::OK;
    }
};

} // namespace gnuradio4::bifrost

#endif
