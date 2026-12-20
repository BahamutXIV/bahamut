#pragma once

#include <cstdint>

namespace bahamut::map
{

// Every weekly reset falls on Tuesday at 02:00 local time, at a fixed offset from
// UTC so daylight saving never moves it. CALIBRATION.
inline constexpr std::int32_t kDefaultWeeklyResetUtcOffsetSeconds = -6 * 60 * 60;

// The first boundary strictly after nowUtc, in Unix seconds.
[[nodiscard]] constexpr std::uint32_t NextWeeklyReset(std::uint32_t nowUtc, std::int32_t utcOffsetSeconds) noexcept
{
    constexpr std::int64_t kWeek = 7 * 24 * 60 * 60;
    // Tuesday 1970-01-06 02:00.
    constexpr std::int64_t kAnchor = 5 * 24 * 60 * 60 + 2 * 60 * 60;
    const std::int64_t     elapsed = std::int64_t{ nowUtc } + utcOffsetSeconds - kAnchor;
    const std::int64_t     weeks   = elapsed >= 0 ? elapsed / kWeek : -((-elapsed + kWeek - 1) / kWeek);
    return static_cast<std::uint32_t>(kAnchor + (weeks + 1) * kWeek - utcOffsetSeconds);
}

} // namespace bahamut::map
