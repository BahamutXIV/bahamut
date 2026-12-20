#pragma once

#include <cstdint>

namespace bahamut::map
{

// SQL source position bits.
inline constexpr std::uint8_t kSqlPositionFront = 1U;
inline constexpr std::uint8_t kSqlPositionRear  = 2U;
inline constexpr std::uint8_t kSqlPositionFlank = 4U;

// Wire position bits.
inline constexpr std::uint8_t kWirePositionFront = 1U;
inline constexpr std::uint8_t kWirePositionRight = 2U;
inline constexpr std::uint8_t kWirePositionRear  = 4U;
inline constexpr std::uint8_t kWirePositionLeft  = 8U;

// SQL stores source Front=1, Rear=2, Flank=4; the Lua action owner consumes
// wire Front=1, Right=2, Rear=4, Left=8. Every dispatch translates through
// this mask.
[[nodiscard]] inline std::uint8_t NormalMobPositionMask(std::uint8_t source) noexcept
{
    return static_cast<std::uint8_t>((source & kSqlPositionFront ? kWirePositionFront : 0U) |
                                     (source & kSqlPositionRear ? kWirePositionRear : 0U) |
                                     (source & kSqlPositionFlank ? kWirePositionRight | kWirePositionLeft : 0U));
}

} // namespace bahamut::map
