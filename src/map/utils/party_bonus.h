#pragma once

#include <cstdint>
#include <span>

namespace bahamut::map
{

enum class PartyBonus : std::uint8_t
{
    None,
    Comradery,
    StrengthInNumbers,
};

inline constexpr int kPartyBonusLevelsBelow    = 10;
inline constexpr int kPartyBonusLevelsAbove    = 5;
inline constexpr int kComraderyMinMembers      = 4;
inline constexpr int kStrengthInNumbersMembers = 8;

// memberLevels lists every roster member this map hosts, selfLevel's owner
// included. A member counts when its level minus selfLevel lies in [-10, +5],
// and the owner always counts at least once.
[[nodiscard]] PartyBonus WantedPartyBonus(std::uint16_t selfLevel, std::span<const std::uint16_t> memberLevels);

} // namespace bahamut::map
