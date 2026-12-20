#pragma once

#include <algorithm>
#include <cstdint>

namespace bahamut::map
{

// Mob-vs-player level difference scales outgoing damage. Only higher-level
// attackers scale up; lower or even
// matches read 1.0. Notorious monsters use the steeper curve.
inline constexpr double kLevelDeltaDamagePerLevel          = 0.035;
inline constexpr double kLevelDeltaDamageCap               = 1.5;
inline constexpr double kNotoriousLevelDeltaDamagePerLevel = 0.075;
inline constexpr double kNotoriousLevelDeltaDamageCap      = 2.5;
inline constexpr int    kLevelDeltaOverpowerGap            = 7;
inline constexpr double kLevelDeltaOverpowerDamagePerLevel = 0.16;
inline constexpr double kLevelDeltaOverpowerDamageCap      = 10.0;

[[nodiscard]] inline double MobPlayerLevelDeltaMultiplier(bool notorious, int levelDelta) noexcept
{
    if (levelDelta <= 0)
    {
        return 1.0;
    }
    const double perLevel = notorious ? kNotoriousLevelDeltaDamagePerLevel : kLevelDeltaDamagePerLevel;
    const double cap      = notorious ? kNotoriousLevelDeltaDamageCap : kLevelDeltaDamageCap;
    if (levelDelta <= kLevelDeltaOverpowerGap)
    {
        return std::min(1.0 + (static_cast<double>(levelDelta) * perLevel), cap);
    }
    const double cappedClose =
        std::min(1.0 + (static_cast<double>(kLevelDeltaOverpowerGap) * perLevel), cap);
    return std::min(
        cappedClose +
            (static_cast<double>(levelDelta - kLevelDeltaOverpowerGap) *
             kLevelDeltaOverpowerDamagePerLevel),
        std::max(cap, kLevelDeltaOverpowerDamageCap));
}

} // namespace bahamut::map
