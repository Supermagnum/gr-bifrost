// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_DETAIL_OPUSVOICECODEC_HPP
#define GNURADIO4_SLEIPNIR_DETAIL_OPUSVOICECODEC_HPP

// Thin libopus wrapper matching gr-opus (OpusEncoderCc / OpusDecoderCc):
// float PCM is clamped to [-1, 1], converted with 32767, and encoded/decoded
// through the same libopus entry points that gr-opus uses.

#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <opus/opus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace gnuradio4::sleipnir::detail {

inline constexpr int kOpusSampleRateHz     = 48000;
inline constexpr int kOpusChannels         = 1;
inline constexpr int kOpusFrameDurationMs  = 40;
inline constexpr int kOpusFrameSamples     = 1920; // 48000 * 40 / 1000
// 7800 bit/s CBR at 40 ms yields 39-byte packets, matching OPUS_STORED_BYTES.
inline constexpr int kOpusVoiceBitrateBps  = 7800;

class OpusVoiceEncoder {
public:
    OpusVoiceEncoder() noexcept { ensureCreated(); }

    OpusVoiceEncoder(const OpusVoiceEncoder&)            = delete;
    OpusVoiceEncoder& operator=(const OpusVoiceEncoder&) = delete;

    OpusVoiceEncoder(OpusVoiceEncoder&& other) noexcept
        : _enc(other._enc)
    {
        other._enc = nullptr;
    }

    OpusVoiceEncoder& operator=(OpusVoiceEncoder&& other) noexcept
    {
        if (this != &other) {
            destroy();
            _enc       = other._enc;
            other._enc = nullptr;
        }
        return *this;
    }

    ~OpusVoiceEncoder() { destroy(); }

    [[nodiscard]] bool ok() const noexcept { return _enc != nullptr; }

    // Encode one 40 ms frame. Writes a CBR packet into out_packet (size OPUS_BYTES_PER_FRAME).
    // The last byte is padding so assembleFrames can store OPUS_STORED_BYTES (39).
    [[nodiscard]] bool encodeFrame(std::span<const float> pcm,
                                   std::span<std::uint8_t> out_packet) noexcept
    {
        if (!ensureCreated() || out_packet.size() < OPUS_BYTES_PER_FRAME) {
            return false;
        }

        std::array<opus_int16, static_cast<std::size_t>(kOpusFrameSamples)> samples{};
        const std::size_t n = std::min(pcm.size(), static_cast<std::size_t>(kOpusFrameSamples));
        for (std::size_t i = 0UZ; i < n; ++i) {
            const float s = std::max(-1.0F, std::min(1.0F, pcm[i]));
            samples[i]    = static_cast<opus_int16>(s * 32767.0F);
        }

        std::array<unsigned char, 4000> packet{};
        const int encoded = ::opus_encode(_enc, samples.data(), kOpusFrameSamples, packet.data(),
                                          static_cast<opus_int32>(packet.size()));
        if (encoded <= 0) {
            return false;
        }

        std::fill(out_packet.begin(), out_packet.begin() + static_cast<std::ptrdiff_t>(OPUS_BYTES_PER_FRAME),
                  static_cast<std::uint8_t>(0));
        const std::size_t copy_n = std::min(static_cast<std::size_t>(encoded), OPUS_STORED_BYTES);
        std::copy(packet.begin(), packet.begin() + static_cast<std::ptrdiff_t>(copy_n), out_packet.begin());
        return true;
    }

    void reset() noexcept
    {
        destroy();
        ensureCreated();
    }

private:
    ::OpusEncoder* _enc{nullptr};

    bool ensureCreated() noexcept
    {
        if (_enc != nullptr) {
            return true;
        }
        int err = OPUS_OK;
        _enc    = ::opus_encoder_create(kOpusSampleRateHz, kOpusChannels, OPUS_APPLICATION_VOIP, &err);
        if (err != OPUS_OK || _enc == nullptr) {
            _enc = nullptr;
            return false;
        }
        if (::opus_encoder_ctl(_enc, OPUS_SET_BITRATE(kOpusVoiceBitrateBps)) != OPUS_OK
            || ::opus_encoder_ctl(_enc, OPUS_SET_VBR(0)) != OPUS_OK
            || ::opus_encoder_ctl(_enc, OPUS_SET_VBR_CONSTRAINT(1)) != OPUS_OK) {
            destroy();
            return false;
        }
        return true;
    }

    void destroy() noexcept
    {
        if (_enc != nullptr) {
            ::opus_encoder_destroy(_enc);
            _enc = nullptr;
        }
    }
};

class OpusVoiceDecoder {
public:
    OpusVoiceDecoder() noexcept { ensureCreated(); }

    OpusVoiceDecoder(const OpusVoiceDecoder&)            = delete;
    OpusVoiceDecoder& operator=(const OpusVoiceDecoder&) = delete;

    OpusVoiceDecoder(OpusVoiceDecoder&& other) noexcept
        : _dec(other._dec)
    {
        other._dec = nullptr;
    }

    OpusVoiceDecoder& operator=(OpusVoiceDecoder&& other) noexcept
    {
        if (this != &other) {
            destroy();
            _dec       = other._dec;
            other._dec = nullptr;
        }
        return *this;
    }

    ~OpusVoiceDecoder() { destroy(); }

    [[nodiscard]] bool ok() const noexcept { return _dec != nullptr; }

    // Decode one stored Opus packet (OPUS_STORED_BYTES) into 1920 float samples.
    [[nodiscard]] bool decodeFrame(std::span<const std::uint8_t> packet,
                                   std::span<float>              pcm_out) noexcept
    {
        if (!ensureCreated() || pcm_out.size() < static_cast<std::size_t>(kOpusFrameSamples)) {
            return false;
        }
        if (packet.empty()) {
            return conceal(pcm_out);
        }

        const unsigned char* data = nullptr;
        opus_int32           len  = 0;
        std::array<unsigned char, OPUS_STORED_BYTES> buf{};
        if (packet.size() == OPUS_STORED_BYTES) {
            data = reinterpret_cast<const unsigned char*>(packet.data());
            len  = static_cast<opus_int32>(OPUS_STORED_BYTES);
        } else {
            const std::size_t copy_n = std::min(packet.size(), OPUS_STORED_BYTES);
            std::copy(packet.begin(), packet.begin() + static_cast<std::ptrdiff_t>(copy_n), buf.begin());
            data = buf.data();
            len  = static_cast<opus_int32>(copy_n);
        }

        // Decode straight into the caller buffer; libopus float output is then clamped in place.
        const int n = ::opus_decode_float(_dec, data, len, pcm_out.data(), kOpusFrameSamples, 0);
        if (n != kOpusFrameSamples) {
            return conceal(pcm_out);
        }
        clampFrame(pcm_out);
        return true;
    }

    // Opus packet-loss concealment: pass a null packet to libopus.
    [[nodiscard]] bool conceal(std::span<float> pcm_out) noexcept
    {
        if (!ensureCreated() || pcm_out.size() < static_cast<std::size_t>(kOpusFrameSamples)) {
            return false;
        }
        const int n = ::opus_decode_float(_dec, nullptr, 0, pcm_out.data(), kOpusFrameSamples, 0);
        if (n != kOpusFrameSamples) {
            std::fill(pcm_out.begin(), pcm_out.begin() + kOpusFrameSamples, 0.0F);
            return false;
        }
        clampFrame(pcm_out);
        return true;
    }

    void reset() noexcept
    {
        destroy();
        ensureCreated();
    }

private:
    static void clampFrame(std::span<float> pcm) noexcept
    {
        for (int i = 0; i < kOpusFrameSamples; ++i) {
            float& s = pcm[static_cast<std::size_t>(i)];
            s        = std::max(-1.0F, std::min(1.0F, s));
        }
    }

    ::OpusDecoder* _dec{nullptr};

    bool ensureCreated() noexcept
    {
        if (_dec != nullptr) {
            return true;
        }
        int err = OPUS_OK;
        _dec    = ::opus_decoder_create(kOpusSampleRateHz, kOpusChannels, &err);
        if (err != OPUS_OK || _dec == nullptr) {
            _dec = nullptr;
            return false;
        }
        return true;
    }

    void destroy() noexcept
    {
        if (_dec != nullptr) {
            ::opus_decoder_destroy(_dec);
            _dec = nullptr;
        }
    }
};

} // namespace gnuradio4::sleipnir::detail

#endif
