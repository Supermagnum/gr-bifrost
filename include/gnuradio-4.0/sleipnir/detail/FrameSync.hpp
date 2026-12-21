// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_DETAIL_FRAMESYNC_HPP
#define GNURADIO4_SLEIPNIR_DETAIL_FRAMESYNC_HPP

#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace gnuradio4::sleipnir::detail {

inline constexpr std::size_t kSyncWordBytes          = 8UZ;
inline constexpr int         kSyncMaxHammingDistance = 6; // allow a few bit errors
inline constexpr int         kResyncAfterLosses      = 3;

inline std::uint64_t loadSyncWordBe(std::span<const std::uint8_t> data) noexcept
{
    std::uint64_t v = 0ULL;
    const std::size_t n = data.size() < kSyncWordBytes ? data.size() : kSyncWordBytes;
    for (std::size_t i = 0UZ; i < n; ++i) {
        v = (v << 8U) | static_cast<std::uint64_t>(data[i]);
    }
    if (n < kSyncWordBytes) {
        v <<= static_cast<unsigned>((kSyncWordBytes - n) * 8UZ);
    }
    return v;
}

inline int syncHammingDistance(std::span<const std::uint8_t> data) noexcept
{
    if (data.size() < kSyncWordBytes) {
        return 64;
    }
    const std::uint64_t got = loadSyncWordBe(data.first(kSyncWordBytes));
    return std::popcount(got ^ SYNC_PATTERN);
}

inline bool syncWordMatch(std::span<const std::uint8_t> data,
                          int max_distance = kSyncMaxHammingDistance) noexcept
{
    return syncHammingDistance(data) <= max_distance;
}

// Sliding correlation: return the first offset whose 8-byte window matches the
// sync word within max_distance. Prefer an exact match if several windows qualify.
inline std::optional<std::size_t> correlateSyncWord(std::span<const std::uint8_t> data,
                                                    std::size_t start = 0UZ,
                                                    int max_distance  = kSyncMaxHammingDistance) noexcept
{
    if (data.size() < kSyncWordBytes || start >= data.size()) {
        return std::nullopt;
    }
    std::optional<std::size_t> best;
    int                        best_dist = max_distance + 1;
    const std::size_t          last      = data.size() - kSyncWordBytes;
    for (std::size_t off = start; off <= last; ++off) {
        const int dist = syncHammingDistance(data.subspan(off));
        if (dist == 0) {
            return off;
        }
        if (dist <= max_distance && dist < best_dist) {
            best_dist = dist;
            best      = off;
        }
    }
    return best;
}

} // namespace gnuradio4::sleipnir::detail

#endif
