#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::map
{

struct MobState;

struct MobStatRanks
{
    std::uint8_t hp           = 3;
    std::uint8_t mp           = 3;
    std::uint8_t strength     = 3;
    std::uint8_t vitality     = 3;
    std::uint8_t dexterity    = 3;
    std::uint8_t intelligence = 3;
    std::uint8_t mind         = 3;
    std::uint8_t piety        = 3;
};

struct MobParameters
{
    std::uint16_t hpMax        = 0;
    std::uint16_t mpMax        = 0;
    std::uint16_t strength     = 0;
    std::uint16_t vitality     = 0;
    std::uint16_t dexterity    = 0;
    std::uint16_t intelligence = 0;
    std::uint16_t mind         = 0;
    std::uint16_t piety        = 0;
    // Level-scaled combat ratings. Zero means the deferred family-rank model
    // left them unset and ApplyMobParameters derives accuracy/evasion.
    std::uint16_t attack   = 0;
    std::uint16_t accuracy = 0;
    std::uint16_t defense  = 0;
    std::uint16_t evasion  = 0;
    // Magic ratings share the physical fallback shape until a dedicated curve
    // or resistance table is available.
    std::uint16_t magicAccuracy = 0;
    std::uint16_t magicEvasion  = 0;
};

struct MobStatOverrides
{
    std::optional<std::uint32_t> hp;
    std::optional<std::uint32_t> mp;
    std::optional<std::uint32_t> strength;
    std::optional<std::uint32_t> vitality;
    std::optional<std::uint32_t> dexterity;
    std::optional<std::uint32_t> intelligence;
    std::optional<std::uint32_t> mind;
    std::optional<std::uint32_t> piety;
    std::optional<std::uint32_t> attack;
    std::optional<std::uint32_t> accuracy;
    std::optional<std::uint32_t> defense;
    std::optional<std::uint32_t> evasion;
};

[[nodiscard]] std::optional<std::uint16_t> CalculateMobRankStat(
    std::uint8_t  rank,
    std::uint16_t level);

[[nodiscard]] std::optional<MobParameters> CalculateMobParameters(
    const MobStatRanks& ranks,
    std::uint16_t       level,
    std::uint32_t       hpOverride,
    std::uint32_t       mpOverride);

// Empirical, retail-directed level-scaled compatibility model. The original
// retail formula remains unrecovered. HP and MP follow calibrated level curves
// (see docs/gameplay/mob-population.md); attributes and ratings use the
// level-scaled stat model.
[[nodiscard]] double        LevelScaledStatMultiplier(std::uint16_t level) noexcept;
[[nodiscard]] std::uint16_t LevelScaledPrimaryStat(std::uint16_t level, bool hardProfile) noexcept;
[[nodiscard]] std::uint16_t LevelScaledAttack(std::uint16_t level, bool hardProfile) noexcept;
[[nodiscard]] std::uint16_t LevelScaledAccuracy(std::uint16_t level, bool hardProfile) noexcept;
[[nodiscard]] std::uint16_t LevelScaledDefense(std::uint16_t level, bool hardProfile) noexcept;
[[nodiscard]] std::uint16_t LevelScaledEvasion(std::uint16_t level, bool hardProfile) noexcept;

[[nodiscard]] std::optional<MobParameters> CalculateLevelScaledMobParameters(
    std::uint16_t           level,
    const MobStatOverrides& poolOverrides,
    std::uint32_t           placementHpOverride,
    std::uint32_t           placementMpOverride,
    std::uint32_t           groupHpOverride,
    std::uint32_t           groupMpOverride,
    bool                    hardProfile,
    std::uint32_t           mobRaceId,
    bool                    caster);

// Detects the candidate notorious marker in an actor-class path leaf.
[[nodiscard]] bool HasNotoriousActorClassMarker(std::string_view actorClassPath) noexcept;

// Spawn-path choke point. Pool overrides win over placement, then group resources;
// null or placeholder values fall through to the level curves, shaped by the
// pool's race family and caster status. MOB_* or NM_* multipliers apply last.
// Class curves and VIT/PIE do not enter HP or MP.
[[nodiscard]] std::optional<MobParameters> ResolveMobSpawnParameters(
    std::uint16_t           level,
    const MobStatOverrides& poolOverrides,
    std::uint32_t           placementHpOverride,
    std::uint32_t           placementMpOverride,
    std::uint32_t           groupHpOverride,
    std::uint32_t           groupMpOverride,
    bool                    hardProfile,
    bool                    notorious,
    std::uint32_t           classJobId,
    std::uint32_t           mobRaceId,
    std::uint32_t           spellListId);

void ApplyMobParameters(
    const MobParameters& parameters,
    std::uint16_t        level,
    MobState&            mob) noexcept;

} // namespace bahamut::map
