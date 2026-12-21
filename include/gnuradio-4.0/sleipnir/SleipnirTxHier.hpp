// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_SLEIPNIRTXHIER_HPP
#define GNURADIO4_SLEIPNIR_SLEIPNIRTXHIER_HPP

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/BlockRegistry.hpp>
#include <gnuradio-4.0/Message.hpp>
#include <gnuradio-4.0/Port.hpp>
#include <gnuradio-4.0/Tensor.hpp>
#include <gnuradio-4.0/annotated.hpp>
#include <gnuradio-4.0/sleipnir/detail/CryptoHelpers.hpp>
#include <gnuradio-4.0/sleipnir/detail/LdpcSuperframe.hpp>
#include <gnuradio-4.0/sleipnir/detail/OpusVoiceCodec.hpp>
#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gnuradio4::sleipnir {

GR_REGISTER_BLOCK(gnuradio4::sleipnir::SleipnirTxHier)

/**
 * SleipnirTxHier — stream-in, message-out hierarchical TX block.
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
 */
struct SleipnirTxHier : gr::Block<SleipnirTxHier, gr::NoTagPropagation> {
    using Description = gr::Doc<"Accumulate float32 audio, Opus-encode, assemble, LDPC-encode and emit coded superframe PDU.">;

    gr::PortIn<float> in{};
    gr::MsgPortOut    control_out{};

    gr::Annotated<std::string, "callsign",           gr::Doc<"Station callsign">>                                  callsign           = std::string("N0CALL");
    gr::Annotated<bool,        "enable_signing",      gr::Doc<"Prepend ECDSA auth frame (requires OpenSSL)">>      enable_signing     = false;
    gr::Annotated<std::string, "private_key_path",    gr::Doc<"Path to PEM private key">>                           private_key_path   = std::string("");
    gr::Annotated<int,         "frames_per_superframe", gr::Doc<"Number of voice frames per superframe">>          frames_per_superframe = 25;
    gr::Annotated<int,         "frame_duration_ms",   gr::Doc<"Voice frame duration in milliseconds">>             frame_duration_ms  = 40;
    gr::Annotated<int,         "voice_frame_bytes",   gr::Doc<"Voice frame byte count (Opus packet size)">>        voice_frame_bytes  = 48;
    gr::Annotated<int,         "frame_size_samples",  gr::Doc<"Audio samples per voice frame (0 = use default 1920)">> frame_size_samples = 1920;
    gr::Annotated<bool,        "enable_ldpc",         gr::Doc<"LDPC-encode assembled frames before emit">>           enable_ldpc        = true;

    GR_MAKE_REFLECTABLE(SleipnirTxHier, in, control_out,
                        callsign, enable_signing, private_key_path,
                        frames_per_superframe, frame_duration_ms,
                        voice_frame_bytes, frame_size_samples, enable_ldpc);

    std::vector<float>              _sample_buf{};
    std::uint32_t                   _superframe_counter{0U};
    detail::OpusVoiceEncoder        _encoder{};
    detail::SuperframeLdpcCodec     _ldpc{};

    int effectiveFrameSizeSamples() const noexcept
    {
        const int fss = static_cast<int>(frame_size_samples);
        return (fss > 0) ? fss : detail::kOpusFrameSamples;
    }

    void start() noexcept { _encoder.reset(); }

    void stop() noexcept { _encoder.reset(); }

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

        _sample_buf.insert(_sample_buf.end(), input.begin(), input.end());

        while (_sample_buf.size() >= required) {
            emitSuperframe();
            _sample_buf.erase(_sample_buf.begin(),
                              _sample_buf.begin() + static_cast<std::ptrdiff_t>(required));
        }

        return gr::work::Status::OK;
    }
};

} // namespace gnuradio4::sleipnir

#endif
