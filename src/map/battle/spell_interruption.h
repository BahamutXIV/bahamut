#pragma once

#include "hash/splitmix64.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bahamut::map
{

// See docs/gameplay/combat-commands.md#spell-interruption for the current rule.
inline constexpr double kSpellInterruptDamagePercentScale           = 1.25;
inline constexpr double kSpellInterruptSkillDeficitScale            = 0.12;
inline constexpr int    kSpellInterruptNeverInterruptLevelDelta     = -2;
inline constexpr int    kSpellInterruptHighLevelDeltaThreshold      = 2;
inline constexpr double kSpellInterruptCloseLevelDeltaScale         = 0.75;
inline constexpr double kSpellInterruptHighLevelDeltaLinearScale    = 4.0;
inline constexpr double kSpellInterruptHighLevelDeltaQuadraticScale = 1.0;
inline constexpr double kSpellInterruptCritBonusRate                = 10.0;
inline constexpr double kSpellInterruptMaxRate                      = 95.0;
inline constexpr double kSpellInterruptLevel50Skill                 = 341.0;
inline constexpr double kSpellInterruptLevelGrowthRate              = 0.45;
// Interrupt text and the mob-caster animation. Mob casters send
// no interrupt text.
inline constexpr std::uint16_t kSpellInterruptedTextId  = 30209U;
inline constexpr std::uint16_t kMobInterruptTextId      = 0U;
inline constexpr std::uint32_t kInterruptAnimationId    = 0x7F000002U;
inline constexpr std::uint32_t kMobInterruptAnimationId = 0x7F000063U;
// A stopped player's late position update can re-anchor inside the grace;
// other displacement past the three-dimensional tolerance cancels the cast.
inline constexpr std::uint64_t kCastMovementGraceMs   = 500U;
inline constexpr double        kCastMovementTolerance = 0.2;

[[nodiscard]] inline double SpellInterruptSkillTarget(const int attackerLevel) noexcept
{
    constexpr double kMaxLevel = 50.0;
    const double     t =
        std::clamp((static_cast<double>(attackerLevel) - 1.0) / (kMaxLevel - 1.0), 0.0, 1.0);
    return kSpellInterruptLevel50Skill *
           std::pow(t, 1.0 / kSpellInterruptLevelGrowthRate);
}

[[nodiscard]] inline double SpellInterruptLevelDeltaBonus(const int levelDelta) noexcept
{
    if (levelDelta <= kSpellInterruptHighLevelDeltaThreshold)
    {
        return levelDelta * kSpellInterruptCloseLevelDeltaScale;
    }

    const double highLevelDelta =
        levelDelta - kSpellInterruptHighLevelDeltaThreshold;
    return (kSpellInterruptHighLevelDeltaThreshold * kSpellInterruptCloseLevelDeltaScale) +
           (highLevelDelta * kSpellInterruptHighLevelDeltaLinearScale) +
           (highLevelDelta * highLevelDelta * kSpellInterruptHighLevelDeltaQuadraticScale);
}

[[nodiscard]] inline double CalculateSpellInterruptRate(
    const int           attackerLevel,
    const int           casterLevel,
    const std::uint32_t casterMaxHp,
    const std::uint32_t damageDealt,
    const double        casterMagicSkill,
    const double        spellInterruptResistance,
    const bool          attackerIsNotorious) noexcept
{
    if (casterMaxHp == 0U || damageDealt == 0U)
    {
        return 0.0;
    }

    const int levelDelta = attackerLevel - casterLevel;
    if (!attackerIsNotorious && levelDelta <= kSpellInterruptNeverInterruptLevelDelta)
    {
        return 0.0;
    }

    const double damagePercent =
        100.0 * static_cast<double>(damageDealt) / static_cast<double>(casterMaxHp);
    const double skillDeficit = SpellInterruptSkillTarget(attackerLevel) - casterMagicSkill;

    const double rate = damagePercent * kSpellInterruptDamagePercentScale +
                        skillDeficit * kSpellInterruptSkillDeficitScale +
                        SpellInterruptLevelDeltaBonus(levelDelta) - spellInterruptResistance;
    return std::clamp(rate, 0.0, kSpellInterruptMaxRate);
}

[[nodiscard]] inline bool RollSpellInterrupt(
    const double        interruptRate,
    const std::uint64_t nowMillis,
    const std::uint32_t targetActorId,
    const std::uint32_t damageDealt) noexcept
{
    if (interruptRate <= 0.0)
    {
        return false;
    }
    const std::uint64_t mixed =
        hash::SplitMix64(
            hash::SplitMix64(nowMillis + 0x9E3779B97F4A7C15ULL) ^
            (static_cast<std::uint64_t>(targetActorId) << 32) ^
            static_cast<std::uint64_t>(damageDealt));
    const double roll =
        static_cast<double>(mixed >> 11) * (100.0 / 9007199254740992.0);
    return roll < interruptRate;
}

} // namespace bahamut::map
