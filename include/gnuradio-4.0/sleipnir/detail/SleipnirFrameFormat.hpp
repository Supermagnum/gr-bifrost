// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_DETAIL_FRAMEFORMAT_HPP
#define GNURADIO4_SLEIPNIR_DETAIL_FRAMEFORMAT_HPP

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace gnuradio4::sleipnir::detail {

// Superframe constants
inline constexpr std::uint64_t SYNC_PATTERN           = 0xDEADBEEFCAFEBABEULL;
inline constexpr std::size_t   VOICE_FRAME_SIZE        = 48UZ; // bytes; matches LDPC k=384
inline constexpr std::size_t   SYNC_FRAME_SIZE         = 48UZ; // bytes
inline constexpr std::size_t   AUTH_FRAME_SIZE         = 64UZ; // bytes: full ECDSA r||s
inline constexpr std::size_t   OPUS_BYTES_PER_FRAME    = 40UZ; // bytes (input)
inline constexpr std::size_t   OPUS_STORED_BYTES       = 39UZ; // bytes stored in frame (bytes 1-39)
inline constexpr std::size_t   MAC_BYTES               = 6UZ;  // metadata/MAC area bytes 40-45
inline constexpr std::size_t   CRC16_BYTES             = 2UZ;
inline constexpr std::size_t   CRC16_OFFSET            = 46UZ;
inline constexpr std::size_t   FRAME_VERSION_OFFSET    = 45UZ;
inline constexpr std::uint8_t  FRAME_FORMAT_VERSION    = 2U; // version 1 was the 49-byte layout without CRC
inline constexpr std::size_t   FRAMES_PER_SUPERFRAME   = 25UZ;
inline constexpr std::size_t   VOICE_FRAMES_PER_SF     = 24UZ;
inline constexpr std::size_t   SIGNED_SUPERFRAME_SIZE  = AUTH_FRAME_SIZE + VOICE_FRAMES_PER_SF * VOICE_FRAME_SIZE;
inline constexpr std::uint8_t  FRAME_TYPE_VOICE        = 0x00U;
inline constexpr std::uint8_t  FRAME_TYPE_SYNC         = 0xFFU;

// Voice frame layout (48 bytes):
//  [0]     : frame_type (0x00 = voice)
//  [1-39]  : Opus data (39 bytes; first 39 of the 40-byte Opus packet)
//  [40-44] : callsign marker / truncated MAC area
//  [45]    : format version (2)
//  [46-47] : CRC-16/CCITT-FALSE over bytes 0-45, big-endian

inline std::uint16_t crc16CcittFalse(std::span<const std::uint8_t> data) noexcept
{
    std::uint16_t crc = 0xFFFFU;
    for (const std::uint8_t byte : data) {
        crc = static_cast<std::uint16_t>(crc ^ (static_cast<std::uint16_t>(byte) << 8U));
        for (int bit = 0; bit < 8; ++bit) {
            if ((crc & 0x8000U) != 0U) {
                crc = static_cast<std::uint16_t>((crc << 1U) ^ 0x1021U);
            } else {
                crc = static_cast<std::uint16_t>(crc << 1U);
            }
        }
    }
    return crc;
}

inline void appendFrameCrc(std::span<std::uint8_t> frame) noexcept
{
    if (frame.size() < VOICE_FRAME_SIZE) {
        return;
    }
    const std::uint16_t crc = crc16CcittFalse(frame.first(CRC16_OFFSET));
    frame[CRC16_OFFSET]     = static_cast<std::uint8_t>((crc >> 8U) & 0xFFU);
    frame[CRC16_OFFSET + 1] = static_cast<std::uint8_t>(crc & 0xFFU);
}

inline bool checkFrameCrc(std::span<const std::uint8_t> frame) noexcept
{
    if (frame.size() < VOICE_FRAME_SIZE) {
        return false;
    }
    const std::uint16_t got = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(frame[CRC16_OFFSET]) << 8U) | frame[CRC16_OFFSET + 1]);
    return got == crc16CcittFalse(frame.first(CRC16_OFFSET));
}

inline std::array<std::uint8_t, VOICE_FRAME_SIZE>
buildVoiceFrame(std::span<const std::uint8_t> opus_in, int frame_num) noexcept
{
    std::array<std::uint8_t, VOICE_FRAME_SIZE> buf{};
    buf[0] = FRAME_TYPE_VOICE;
    const std::size_t copy_len = std::min(opus_in.size(), OPUS_STORED_BYTES);
    std::memcpy(buf.data() + 1, opus_in.data(), copy_len);
    buf[FRAME_VERSION_OFFSET] = FRAME_FORMAT_VERSION;
    appendFrameCrc(buf);
    (void)frame_num;
    return buf;
}

inline std::array<std::uint8_t, SYNC_FRAME_SIZE>
buildSyncFrame(std::uint32_t superframe_counter) noexcept
{
    std::array<std::uint8_t, SYNC_FRAME_SIZE> buf{};

    const std::uint64_t pat = SYNC_PATTERN;
    buf[0] = static_cast<std::uint8_t>((pat >> 56U) & 0xFFU);
    buf[1] = static_cast<std::uint8_t>((pat >> 48U) & 0xFFU);
    buf[2] = static_cast<std::uint8_t>((pat >> 40U) & 0xFFU);
    buf[3] = static_cast<std::uint8_t>((pat >> 32U) & 0xFFU);
    buf[4] = static_cast<std::uint8_t>((pat >> 24U) & 0xFFU);
    buf[5] = static_cast<std::uint8_t>((pat >> 16U) & 0xFFU);
    buf[6] = static_cast<std::uint8_t>((pat >>  8U) & 0xFFU);
    buf[7] = static_cast<std::uint8_t>( pat         & 0xFFU);

    buf[8]  = static_cast<std::uint8_t>((superframe_counter >> 24U) & 0xFFU);
    buf[9]  = static_cast<std::uint8_t>((superframe_counter >> 16U) & 0xFFU);
    buf[10] = static_cast<std::uint8_t>((superframe_counter >>  8U) & 0xFFU);
    buf[11] = static_cast<std::uint8_t>( superframe_counter         & 0xFFU);
    buf[FRAME_VERSION_OFFSET] = FRAME_FORMAT_VERSION;
    appendFrameCrc(buf);
    return buf;
}

// Return true if the bytes starting at data contain the sync pattern.
inline bool isSyncFrame(std::span<const std::uint8_t> data) noexcept
{
    if (data.size() < 8UZ) {
        return false;
    }
    const std::uint64_t pat = SYNC_PATTERN;
    return data[0] == static_cast<std::uint8_t>((pat >> 56U) & 0xFFU)
        && data[1] == static_cast<std::uint8_t>((pat >> 48U) & 0xFFU)
        && data[2] == static_cast<std::uint8_t>((pat >> 40U) & 0xFFU)
        && data[3] == static_cast<std::uint8_t>((pat >> 32U) & 0xFFU)
        && data[4] == static_cast<std::uint8_t>((pat >> 24U) & 0xFFU)
        && data[5] == static_cast<std::uint8_t>((pat >> 16U) & 0xFFU)
        && data[6] == static_cast<std::uint8_t>((pat >>  8U) & 0xFFU)
        && data[7] == static_cast<std::uint8_t>( pat         & 0xFFU);
}

inline void embedCallsignMarker(std::array<std::uint8_t, VOICE_FRAME_SIZE>& frame,
                                 std::string_view                            callsign) noexcept
{
    constexpr std::size_t kCallsignOffset = 40UZ;
    constexpr std::size_t kMaxChars       = 5UZ;
    const std::size_t     n               = std::min(callsign.size(), kMaxChars);
    for (std::size_t i = 0UZ; i < kMaxChars; ++i) {
        frame[kCallsignOffset + i] = (i < n) ? static_cast<std::uint8_t>(callsign[i]) : static_cast<std::uint8_t>(' ');
    }
    appendFrameCrc(frame);
}

inline bool hasCallsignMarker(std::span<const std::uint8_t> frame,
                               std::string_view              callsign) noexcept
{
    if (frame.size() < 45UZ || callsign.empty()) {
        return false;
    }
    constexpr std::size_t kCallsignOffset = 40UZ;
    const std::size_t     n               = std::min(callsign.size(), 5UZ);
    for (std::size_t i = 0UZ; i < n; ++i) {
        if (frame[kCallsignOffset + i] != static_cast<std::uint8_t>(callsign[i])) {
            return false;
        }
    }
    return true;
}

// Signed superframe layout: 64-byte auth (ECDSA r||s) followed by 24 x 48-byte voice frames.
// Detection uses the unique size (1216 bytes; 1216 % 48 != 0).
inline bool looksLikeSignedSuperframe(std::span<const std::uint8_t> data) noexcept
{
    if (data.size() < SIGNED_SUPERFRAME_SIZE) {
        return false;
    }
    // Unsigned voice/sync PDUs are always a multiple of 48 bytes. A 64-byte
    // auth prefix makes a complete signed superframe 1216 bytes (1216 % 48 != 0).
    return (data.size() % VOICE_FRAME_SIZE) != 0UZ;
}

inline std::span<const std::uint8_t> signedSuperframeVoiceBytes(std::span<const std::uint8_t> data) noexcept
{
    if (data.size() < SIGNED_SUPERFRAME_SIZE) {
        return {};
    }
    return data.subspan(AUTH_FRAME_SIZE, VOICE_FRAMES_PER_SF * VOICE_FRAME_SIZE);
}

inline std::vector<std::uint8_t>
assembleFrames(std::span<const std::uint8_t> opus_data_960,
               std::string_view              callsign,
               bool                          prepend_sync,
               std::uint32_t                 superframe_counter) noexcept
{
    std::vector<std::uint8_t> out;
    out.reserve((prepend_sync ? SYNC_FRAME_SIZE : 0UZ) + VOICE_FRAMES_PER_SF * VOICE_FRAME_SIZE);

    if (prepend_sync) {
        auto sf = buildSyncFrame(superframe_counter);
        out.insert(out.end(), sf.begin(), sf.end());
    }

    for (std::size_t f = 0UZ; f < VOICE_FRAMES_PER_SF; ++f) {
        const std::size_t offset = f * OPUS_BYTES_PER_FRAME;
        std::span<const std::uint8_t> opus_chunk;
        if (offset < opus_data_960.size()) {
            const std::size_t avail = std::min(OPUS_BYTES_PER_FRAME, opus_data_960.size() - offset);
            opus_chunk = opus_data_960.subspan(offset, avail);
        }

        std::array<std::uint8_t, OPUS_BYTES_PER_FRAME> padded{};
        const std::size_t copy_n = std::min(opus_chunk.size(), OPUS_BYTES_PER_FRAME);
        std::memcpy(padded.data(), opus_chunk.data(), copy_n);

        auto vf = buildVoiceFrame(std::span<const std::uint8_t>(padded), static_cast<int>(f + 1U));
        embedCallsignMarker(vf, callsign);
        out.insert(out.end(), vf.begin(), vf.end());
    }

    return out;
}

} // namespace gnuradio4::sleipnir::detail

#endif
