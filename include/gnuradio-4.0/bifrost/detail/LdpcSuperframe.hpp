// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_BIFROST_DETAIL_LDPCSUPERFRAME_HPP
#define GNURADIO4_BIFROST_DETAIL_LDPCSUPERFRAME_HPP

#include <gnuradio-4.0/bifrost/detail/LdpcCodec.hpp>
#include <gnuradio-4.0/bifrost/detail/BifrostFrameFormat.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gnuradio4::bifrost::detail {

inline constexpr std::string_view kLdpcVoiceMatrix = "ldpc_matrices/ldpc_voice_576_384.alist";
inline constexpr std::string_view kLdpcAuth1536    = "ldpc_matrices/ldpc_auth_1536_512.alist";
inline constexpr std::string_view kLdpcAuth768     = "ldpc_matrices/ldpc_auth_768_256.alist";

inline constexpr std::size_t kLdpcVoiceInfoBytes  = 48UZ;  // k=384
inline constexpr std::size_t kLdpcVoiceCodedBytes = 72UZ;  // n=576
inline constexpr std::size_t kLdpcAuth64InfoBytes = 64UZ;
inline constexpr std::size_t kLdpcAuth64CodedBytes = 192UZ; // n=1536
inline constexpr std::size_t kLdpcAuth32InfoBytes = 32UZ;
inline constexpr std::size_t kLdpcAuth32CodedBytes = 96UZ;  // n=768

struct SuperframeLdpcCodec {
    LdpcMatrix voice{};
    LdpcMatrix auth64{};
    LdpcMatrix auth32{};
    bool       ready{false};

    void load()
    {
        voice  = loadLdpcMatrixWithGenerator(kLdpcVoiceMatrix);
        auth64 = loadLdpcMatrixWithGenerator(kLdpcAuth1536);
        auth32 = loadLdpcMatrixWithGenerator(kLdpcAuth768);
        ready  = true;
    }
};

inline std::vector<std::uint8_t> encodeVoiceOrSyncFrame(std::span<const std::uint8_t> frame48, const LdpcMatrix& voice)
{
    std::vector<std::uint8_t> info(kLdpcVoiceInfoBytes, 0U);
    const std::size_t n = std::min(frame48.size(), kLdpcVoiceInfoBytes);
    std::copy_n(frame48.begin(), n, info.begin());
    return ldpcEncodeBytes(info, voice);
}

inline std::vector<std::uint8_t> ldpcEncodeSuperframe(std::span<const std::uint8_t> assembled, SuperframeLdpcCodec& codec)
{
    if (!codec.ready) {
        codec.load();
    }
    std::vector<std::uint8_t> out;
    std::size_t cursor = 0UZ;
    if (looksLikeSignedSuperframe(assembled) && assembled.size() >= AUTH_FRAME_SIZE) {
        const auto coded = ldpcEncodeBytes(assembled.first(AUTH_FRAME_SIZE), codec.auth64);
        out.insert(out.end(), coded.begin(), coded.end());
        cursor = AUTH_FRAME_SIZE;
    }
    while (cursor + VOICE_FRAME_SIZE <= assembled.size()) {
        const auto coded = encodeVoiceOrSyncFrame(assembled.subspan(cursor, VOICE_FRAME_SIZE), codec.voice);
        out.insert(out.end(), coded.begin(), coded.end());
        cursor += VOICE_FRAME_SIZE;
    }
    return out;
}

inline std::vector<std::complex<float>> bytesToQpsk(std::span<const std::uint8_t> data)
{
    // Coherent Gray QPSK. Bits are taken MSB first.
    // even bit -> I, odd bit -> Q, bit 0 maps to +1/sqrt(2).
    // 00 -> (+1+j)/sqrt(2), 01 -> (+1-j)/sqrt(2),
    // 10 -> (-1+j)/sqrt(2), 11 -> (-1-j)/sqrt(2).
    const float scale = 1.0F / std::sqrt(2.0F);
    std::vector<std::complex<float>> symbols;
    symbols.reserve((data.size() * 8UZ + 1UZ) / 2UZ);
    int pending = -1;
    for (const std::uint8_t byte : data) {
        for (int bit = 7; bit >= 0; --bit) {
            const int value = (byte >> bit) & 1;
            if (pending < 0) {
                pending = value;
                continue;
            }
            const float i = pending == 0 ? scale : -scale;
            const float q = value == 0 ? scale : -scale;
            symbols.emplace_back(i, q);
            pending = -1;
        }
    }
    if (pending >= 0) {
        const float i = pending == 0 ? scale : -scale;
        symbols.emplace_back(i, scale);
    }
    return symbols;
}

inline std::vector<float> qpskSymbolsToLlrs(std::span<const std::complex<float>> symbols, float noise_var = 0.1F)
{
    // Bit mapping matches tests/test_itu_vhf_channel.py bytes_to_qpsk:
    // even bit -> I, odd bit -> Q, bit 0 maps to +1/sqrt(2).
    // LLR = log(P(bit=0)/P(bit=1)) is positive when the corresponding axis is positive.
    const float nv = std::max(noise_var, 1.0e-6F);
    const float scale = 2.0F * std::sqrt(2.0F) / nv;
    std::vector<float> llr;
    llr.reserve(symbols.size() * 2UZ);
    for (const auto& s : symbols) {
        llr.push_back(scale * s.real());
        llr.push_back(scale * s.imag());
    }
    return llr;
}

struct SuperframeLdpcDecode {
    std::vector<std::uint8_t> frames{};
    bool                      all_ok{true};
    std::size_t               failed_frames{0UZ};
};

inline SuperframeLdpcDecode ldpcDecodeSuperframeLlrs(std::span<const float> llrs,
                                                     bool                   signed_hint,
                                                     SuperframeLdpcCodec&   codec,
                                                     int                    max_iter = kLdpcDefaultMaxIterations)
{
    if (!codec.ready) {
        codec.load();
    }
    SuperframeLdpcDecode out;
    std::size_t cursor = 0UZ;
    const std::size_t auth_llr = codec.auth64.n;
    if (signed_hint && llrs.size() >= auth_llr) {
        const auto dec = ldpcDecodeSoft(llrs.subspan(0UZ, auth_llr), codec.auth64, max_iter);
        if (dec.success) {
            out.frames.insert(out.frames.end(), dec.info_bytes.begin(), dec.info_bytes.end());
        } else {
            out.frames.insert(out.frames.end(), AUTH_FRAME_SIZE, 0U);
            out.all_ok = false;
            ++out.failed_frames;
        }
        cursor = auth_llr;
    }
    const std::size_t voice_llr = codec.voice.n;
    while (cursor + voice_llr <= llrs.size()) {
        const auto dec = ldpcDecodeSoft(llrs.subspan(cursor, voice_llr), codec.voice, max_iter);
        std::array<std::uint8_t, VOICE_FRAME_SIZE> frame{};
        if (dec.success) {
            const std::size_t copy_n = std::min({dec.info_bytes.size(), kLdpcVoiceInfoBytes, VOICE_FRAME_SIZE});
            std::copy_n(dec.info_bytes.begin(), copy_n, frame.begin());
        } else {
            frame[0] = 0x42U; // not a voice or sync type; RX/parser treat this as lost
            out.all_ok = false;
            ++out.failed_frames;
        }
        out.frames.insert(out.frames.end(), frame.begin(), frame.end());
        cursor += voice_llr;
    }
    return out;
}

inline bool looksLikeCodedSignedSuperframeBytes(std::size_t nbytes) noexcept
{
    const std::size_t signed_bytes = kLdpcAuth64CodedBytes + VOICE_FRAMES_PER_SF * kLdpcVoiceCodedBytes;
    return nbytes >= signed_bytes;
}

inline bool looksLikeCodedSignedSuperframeLlrs(std::size_t nllr) noexcept
{
    const std::size_t signed_llr = 1536UZ + VOICE_FRAMES_PER_SF * 576UZ;
    return nllr >= signed_llr;
}

} // namespace gnuradio4::bifrost::detail

#endif
