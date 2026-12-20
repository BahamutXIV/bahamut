#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace bahamut::map
{

// Shared tactical-point gain formulas for player and mob combat.
inline constexpr double kStoreTpGainPerPoint = 0.001;

// Assassin/Fencer-style dual wield keeps normal TP on the main hit and grants
// a smaller supplemental award on the offhand hit.
inline constexpr double kDualWieldOffhandTpScale = 0.35;

// A battle NPC's landed auto-attack adds a flat 300 TP whatever
// its delay.
inline constexpr std::uint16_t kMobLandedSwingTp = 300U;

// Battle NPC damage-taken TP is 1600 times the share of max HP lost.
inline constexpr double kMobDefenderTpPerMaxHpShare = 1600.0;

[[nodiscard]] inline std::uint16_t CalculateSwingTpGain(
    const std::uint64_t attackDelayMs,
    const std::int32_t  storeTp,
    const double        scale = 1.0) noexcept
{
    const double scaled = (static_cast<double>(attackDelayMs) / 10.0) *
                          (1.0 + static_cast<double>(storeTp) * kStoreTpGainPerPoint) *
                          std::max(0.0, scale);
    // Swing TP rounds half up. A drained or negative Store TP total still
    // moves TP by one point per hit.
    return static_cast<std::uint16_t>(std::max(1.0, std::round(scaled)));
}

struct DefenderTpAnchor
{
    std::uint16_t level;
    double        tpPerHp;
};

// Player damage-taken TP per HP lost at observed levels. Gains
// interpolate log-linearly between anchors; below the first anchor k grows
// by e^0.065 per level and above the last the final segment's slope extends.
inline constexpr std::array<DefenderTpAnchor, 4> kPlayerDefenderTpAnchors{ {
    { 26U, 0.827 },
    { 27U, 0.7762 },
    { 30U, 0.637 },
    { 50U, 0.178 },
} };
inline constexpr double                          kPlayerDefenderTpLowLevelSlope = 0.065;

[[nodiscard]] inline double PlayerDefenderTpPerHp(const std::uint16_t defenderLevel) noexcept
{
    const double level = static_cast<double>(defenderLevel);
    const auto&  first = kPlayerDefenderTpAnchors.front();
    if (defenderLevel <= first.level)
    {
        return first.tpPerHp *
               std::exp(kPlayerDefenderTpLowLevelSlope * (static_cast<double>(first.level) - level));
    }
    std::size_t upper = 1U;
    while (upper + 1U < kPlayerDefenderTpAnchors.size() &&
           defenderLevel > kPlayerDefenderTpAnchors[upper].level)
    {
        ++upper;
    }
    const auto& low  = kPlayerDefenderTpAnchors[upper - 1U];
    const auto& high = kPlayerDefenderTpAnchors[upper];
    if (defenderLevel == high.level)
    {
        return high.tpPerHp;
    }
    const double t = (level - static_cast<double>(low.level)) /
                     static_cast<double>(high.level - low.level);
    return std::exp(std::log(low.tpPerHp) + t * (std::log(high.tpPerHp) - std::log(low.tpPerHp)));
}

[[nodiscard]] inline std::uint16_t CalculatePlayerStyleDefenderTpGain(
    const std::uint16_t defenderLevel,
    const std::uint32_t damageTaken) noexcept
{
    if (damageTaken == 0U)
    {
        return 0U;
    }

    // The epsilon keeps a product that is an exact integer, such as an
    // anchor times 10000, from rounding up on binary error.
    const double gain = std::ceil(
        PlayerDefenderTpPerHp(defenderLevel) * static_cast<double>(damageTaken) - 1e-6);
    return static_cast<std::uint16_t>(std::min(gain, 65535.0));
}

[[nodiscard]] inline std::uint16_t CalculateMobStyleDefenderTpGain(
    const std::uint32_t damageTaken,
    const std::uint32_t defenderMaxHp) noexcept
{
    if (damageTaken == 0U || defenderMaxHp == 0U)
    {
        return 0U;
    }

    const double gain = std::ceil(
        static_cast<double>(damageTaken) * kMobDefenderTpPerMaxHpShare / static_cast<double>(defenderMaxHp));
    return static_cast<std::uint16_t>(std::min(gain, 65535.0));
}

// Battle System Adjustments (settings/default/main.lua) scale the event gain
// after the retail caps. A negative multiplier is ignored; zero silences.
[[nodiscard]] inline std::uint16_t ScaleTpGain(
    const std::uint16_t gain,
    const double        mult) noexcept
{
    const double factor = mult < 0.0 ? 1.0 : mult;
    return static_cast<std::uint16_t>(static_cast<double>(gain) * factor);
}

} // namespace bahamut::map
