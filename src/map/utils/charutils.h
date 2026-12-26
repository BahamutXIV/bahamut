#pragma once

#include "battle/experience_curve.h"
#include "class_id.h"
#include "db/database.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::map
{

class BattleEntity;
struct CharacterAttributeAllocation;
struct CharacterCore;
struct CharacterParameters;
struct CharacterFoodBonus;

// The lookup is loaded once while composing a DB-backed map runtime. Keeping
// this query here makes the map's character-growth policy independent from
// persistence and from the packet-facing character state types.
inline constexpr std::string_view kGetExpBaseSql =
    "SELECT level, exp_to_next_level, physical_bonus_point, "
    "physical_bonus_max_per_attribute FROM exp_level_growth ORDER BY level";

enum class LevelGrowthError
{
    None,
    QueryFailed,
    InvalidRow,
    Incomplete
};

struct LevelGrowthResult
{
    LevelGrowthError error = LevelGrowthError::None;
    db::DbStatus     dbStatus;
    LevelGrowth      growth;

    [[nodiscard]] bool Succeeded() const;
};

struct PlayerResourceMaximums
{
    std::int64_t hpMax = 0;
    std::int64_t mpMax = 0;
};

struct PlayerResourceGrowth
{
    std::int64_t hp       = 0;
    std::int64_t mp       = 0;
    std::int64_t vitality = 0;
    std::int64_t piety    = 0;
};

struct PlayerEquipmentBonuses
{
    std::int32_t hp           = 0;
    std::int32_t mp           = 0;
    std::int32_t strength     = 0;
    std::int32_t vitality     = 0;
    std::int32_t dexterity    = 0;
    std::int32_t intelligence = 0;
    std::int32_t mind         = 0;
    std::int32_t piety        = 0;
    std::int32_t accuracy     = 0;
    std::int32_t evasion      = 0;
    std::int32_t defense      = 0;
    // Reviewed battle ids beyond the base display set (the client_parameter_id
    // values in data/consumable_effects.yaml).
    std::int32_t attack              = 0;
    std::int32_t magicAccuracy       = 0;
    std::int32_t magicEvasion        = 0;
    std::int32_t criticalHitRating   = 0;
    std::int32_t attackMagicPotency  = 0;
    std::int32_t healingMagicPotency = 0;
    std::int32_t fireResistance      = 0;
    std::int32_t iceResistance       = 0;
    std::int32_t windResistance      = 0;
    std::int32_t earthResistance     = 0;
    std::int32_t lightningResistance = 0;
    std::int32_t waterResistance     = 0;
    std::int32_t craftsmanship       = 0;
    std::int32_t magicCraftsmanship  = 0;
    std::int32_t control             = 0;
    std::int32_t gathering           = 0;
    std::int32_t output              = 0;
    std::int32_t perception          = 0;

    std::int32_t criticalHitEvasion      = 0;
    std::int32_t criticalHitAttackPower  = 0;
    std::int32_t criticalHitResilience   = 0;
    std::int32_t enhancementMagicPotency = 0;
    std::int32_t enfeeblingMagicPotency  = 0;
    std::int32_t magicCritPotency        = 0;
    std::int32_t parry                   = 0;
    std::int32_t blockRate               = 0;
    std::int32_t storeTp                 = 0;
};

// Flat values of the passive stat traits the active base class holds.
struct PlayerTraitBonuses
{
    bool         operator==(const PlayerTraitBonuses&) const = default;
    std::int32_t accuracy                                    = 0;
    std::int32_t evasion                                     = 0;
    std::int32_t attack                                      = 0;
    std::int32_t defense                                     = 0;
    std::int32_t criticalHitRating                           = 0;
    std::int32_t criticalHitEvasion                          = 0;
    std::int32_t criticalHitAttackPower                      = 0;
    std::int32_t criticalHitResilience                       = 0;
    std::int32_t attackMagicPotency                          = 0;
    std::int32_t healingMagicPotency                         = 0;
    std::int32_t enhancementMagicPotency                     = 0;
    std::int32_t enfeeblingMagicPotency                      = 0;
    std::int32_t magicAccuracy                               = 0;
    std::int32_t magicCritPotency                            = 0;
    std::int32_t parry                                       = 0;
    std::int32_t blockRate                                   = 0;
    std::int32_t storeTp                                     = 0;
};

// The stat line combat formulas measure a character against. Attributes come
// from the class profile and the automatic bonus allocation. Attack, Defense
// (with the expected gear Defense), Magic and weapon damage are level curves.
// Class id 0 and classes without a profile read as the default profile.
struct ExpectedStats
{
    std::int32_t strength     = 0;
    std::int32_t vitality     = 0;
    std::int32_t dexterity    = 0;
    std::int32_t intelligence = 0;
    std::int32_t mind         = 0;
    std::int32_t piety        = 0;
    // Attack counts the level base plus two thirds of STR. Defense counts the
    // expected gear Defense plus 0.67 per VIT.
    double attack               = 0.0;
    double defense              = 0.0;
    double gearDefense          = 0.0;
    double magic                = 0.0;
    double expectedWeaponDamage = 0.0;
};

[[nodiscard]] ExpectedStats CalculateExpectedStats(
    ClassId       classJobId,
    std::uint16_t level);

[[nodiscard]] std::optional<PlayerResourceMaximums> CalculatePlayerResourceMaximums(
    ClassId       classJobId,
    std::uint16_t level,
    std::int64_t  vitality,
    std::int64_t  piety);

[[nodiscard]] std::optional<PlayerResourceGrowth> CalculatePlayerResourceGrowth(
    ClassId       classJobId,
    std::uint16_t level);

[[nodiscard]] bool RecalculatePlayerParameters(
    CharacterCore&                character,
    const PlayerEquipmentBonuses& equipment = {},
    const PlayerTraitBonuses&     traits    = {}) noexcept;
// Consumable percentages use the combat bonus for attack magic potency (modifier 23).
[[nodiscard]] std::optional<std::uint16_t> PlayerFoodParameter(
    const CharacterParameters& parameters, std::uint32_t modifierId) noexcept;
void               ClearPlayerFoodBonuses(CharacterCore& character) noexcept;
[[nodiscard]] bool ApplyPlayerFoodBonuses(
    CharacterCore& character, std::span<const CharacterFoodBonus> bonuses, const CharacterParameters& previous);

void               ClearPlayerAttributeMedicineBonuses(CharacterCore& character) noexcept;
[[nodiscard]] bool ApplyPlayerAttributeMedicineBonuses(
    CharacterCore& character, const CharacterParameters& previous, std::uint64_t nowMillis);
[[nodiscard]] std::int32_t PlayerAttributeMedicineModifier(
    const CharacterCore& character, std::uint32_t modifierId, std::uint64_t nowMillis) noexcept;

void CopyPlayerParametersToBattleEntity(
    const CharacterParameters& parameters,
    BattleEntity&              entity) noexcept;

class QueryLevelGrowth final
{
public:
    [[nodiscard]] LevelGrowthResult GetLevelGrowth();
};

// Pure allocation policy. A missing value means that the corresponding
// policy is not defined for that level (as for levels 1-9 in retail data).
struct CharacterBonusPolicy
{
    std::int32_t budget = 0;
    std::int32_t cap    = 0;
};

[[nodiscard]] std::optional<CharacterBonusPolicy> GetCharacterBonusPolicy(
    const LevelGrowth& growth,
    ClassId            classId,
    std::int16_t       level) noexcept;

// Clamps a loaded allocation to policy: each stat to [0, cap], then trims
// the largest stats until the total fits the budget. Corrupt/overspent rows
// degrade gracefully instead of inflating stats or bricking login; the
// stored row is left untouched (re-clamped every load).
void ClampAttributeAllocationToPolicy(
    CharacterAttributeAllocation& allocation,
    const CharacterBonusPolicy&   policy) noexcept;

// Bounds the character's active-class allocation to the policy of its stored
// class level, and returns that policy. A level without a policy (below 10, or
// a class without bonus points) allows no spent points, so the allocation is
// zeroed. Call before any stat projection so derived stats, budget and
// combat all see the same bounded allocation.
std::optional<CharacterBonusPolicy> BoundCharacterAttributeAllocation(
    const LevelGrowth& growth,
    CharacterCore&     character) noexcept;

} // namespace bahamut::map
