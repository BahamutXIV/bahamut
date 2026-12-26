#pragma once

#include "actor/status_effect.h"
#include "ai/helpers/target_find.h"
#include "battle/battle_displacement.h"
#include "class_id.h"
#include "protocol/game/s2c/command_results.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::map
{

enum class BattleCommandType : std::uint8_t
{
    None        = 0,
    AutoAttack  = 1,
    Ability     = 2,
    Magic       = 3,
    WeaponSkill = 4,
    Range       = 5,
    Item        = 6,
};

enum class ActionResolution : std::uint8_t
{
    Hit      = 0,
    Miss     = 1,
    Critical = 2,
    Resist   = 3,
    Block    = 4,
    Parry    = 5,
    Evade    = 6,
};

// Damage action tags gate retaliation to landed physical, non-ranged,
// non-rear hits. They pass through DamageMob /
// DamagePlayer so skill and spell hits can retaliate once tagged.
enum class DamageActionType : std::uint8_t
{
    AutoAttack  = 0,
    Skill       = 1,
    Spell       = 2,
    PoisonPulse = 3,
    ScriptKill  = 4, // Scripted or GM HP 0: skips every damage-taken reduction.
};

[[nodiscard]] constexpr std::uint8_t ToRawBattleCommandType(BattleCommandType type) noexcept
{
    return static_cast<std::uint8_t>(type);
}

struct ManualShotEquipment
{
    std::uint64_t bowInstanceId   = 0;
    std::uint64_t arrowInstanceId = 0;
    std::uint32_t arrowItemId     = 0;
    std::uint8_t  arrowQuality    = 0;

    bool operator==(const ManualShotEquipment&) const = default;
};

// A waiting player input has no frozen price, AoE origin or pending effect.
// Its actor/context identities are revalidated before normal admission.
struct PendingPlayerBattleCommand
{
    std::uint16_t              commandId   = 0;
    BattleCommandType          commandType = BattleCommandType::None;
    std::string                scriptName;
    ActorHandle                caster;
    ActorHandle                target;
    TargetFilter               targetFilter;
    std::uint64_t              registrationGeneration      = 0;
    std::uint64_t              worldRegistrationGeneration = 0;
    ClassId                    classId                     = kNoClassId;
    std::uint16_t              level                       = 0;
    ClassId                    job                         = kNoClassId;
    std::uint32_t              zone                        = 0;
    std::uint64_t              contentGroup                = 0;
    std::uint64_t              contentInstance             = 0;
    std::optional<std::string> privateArea;
    std::uint32_t              privateAreaType = 0;
};

struct BattleCommandRequest
{
    std::uint32_t     sourceActorId = 0;
    std::uint32_t     targetActorId = 0;
    BattleCommandType commandType   = BattleCommandType::None;
    std::uint32_t     commandId     = 0;
    std::uint64_t     queuedAt      = 0;
    std::string       scriptName;
    // Admission freezes the combo for geometry, TP cost and Lua hit/potency inputs.
    bool isCombo = false;
    // Ground-telegraph snapshot: AoE origin captured at queue time so the
    // selected actor may move while the command casts. Set only for AoE
    // commands; CollectAoeTargets prefers it over live positions.
    bool                         hasAoeOrigin    = false;
    double                       aoeOriginX      = 0.000;
    double                       aoeOriginY      = 0.000;
    double                       aoeOriginZ      = 0.000;
    double                       aoeOriginFacing = 0.000;
    std::optional<std::uint32_t> effectiveMpQuote;
    // Instance generation of the Parsimony status that halved effectiveMpQuote
    // at admission; 0 when the quote was not halved.
    std::uint64_t                      parsimonyGeneration = 0;
    std::optional<ManualShotEquipment> manualShotEquipment;
    bool                               additionalAction = false;
    std::optional<ActorHandle>         validCasterHandle;
    std::optional<ActorHandle>         validTargetHandle;
    TargetFilter                       validTargetFilter;
    std::uint16_t                      validClass           = 0;
    std::uint16_t                      validLevel           = 0;
    std::uint32_t                      validJob             = 0;
    std::uint32_t                      validZone            = 0;
    std::uint64_t                      validContentGroup    = 0;
    std::uint64_t                      validContentInstance = 0;
    std::optional<std::string>         validPrivateArea;
    std::uint32_t                      validPrivateAreaType = 0;
    // Magic TP is nominal; mob skills retain the exact catalog TP quote.
    std::optional<std::uint32_t> nominalTpQuote;
    // Pool identity remains fixed while a normal mob command is queued.
    std::uint32_t validMobPoolId      = 0;
    std::uint32_t validMobBattleNpcId = 0;
    std::uint32_t validMobClassId     = 0;
    // The spec's declared enmity limits, frozen at admission.
    std::uint16_t enmityCutMax = 0;
    bool          partyEnmity  = false;
    // False when the shot was cast inside the command's combo minimum distance.
    bool comboDistanceMet = true;
};

// Runtime-only combat values supplied when a command is dispatched to Lua.
// They intentionally do not become part of the queued request contract.
struct BattleCommandDispatchStats
{
    std::uint16_t sourceAccuracy          = 0;
    std::uint16_t targetEvasion           = 0;
    std::uint16_t sourceWeaponDamagePower = 0;
    std::uint16_t targetDefense           = 0;
    std::uint16_t targetVitality          = 0;
    // Candidate critical-hit inputs for Lua dispatch. These remain separate
    // from the approved auto-attack stat producers until that contract lands.
    std::uint16_t sourceCritRating     = 0;
    std::uint16_t targetCritEvasion    = 0;
    std::uint16_t sourceCritPower      = 0;
    std::uint16_t targetCritResilience = 0;
    std::uint16_t sourceLevel          = 1;
    std::uint16_t targetLevel          = 1;
    // Magic accuracy and resist tiers.
    std::uint16_t sourceMagicAccuracy       = 0;
    std::uint16_t targetMagicEvasion        = 0;
    std::uint16_t sourceAttackMagicPotency  = 0;
    std::uint16_t sourceHealingMagicPotency = 0;
    // Element-agnostic offensive proficiency (modifier 166) and defender
    // magic resistance (modifier 72). Per-command element linkage stays
    // unknown, so element-specific potencies never feed these.
    std::uint16_t sourceElementalSkill  = 0;
    std::uint16_t targetMagicResistance = 0;
    // Positional and combo state.
    // hitDirection uses CommandResult HitDirection bits (Front=1,Right=2,Rear=4,Left=8).
    std::uint8_t hitDirection = 1;
    bool         isCombo      = false;
    bool         wasCrit      = false;
    // Static action fields copied from the registry spec at dispatch time so
    // Lua can seed the per-command action table. Appended
    // after the combat values to preserve aggregate initialization order.
    std::uint16_t skillBasePotency      = 0;
    std::uint16_t skillTpCost           = 0;
    std::uint16_t skillMpCost           = 0;
    std::uint32_t skillCastTimeMs       = 0;
    std::uint32_t skillRecastSeconds    = 0;
    std::uint32_t skillStatusId         = 0;
    std::uint32_t skillStatusDuration   = 0;
    float         skillStatusChance     = 0.0F;
    float         skillAccuracyModifier = 0.0F;
    std::uint8_t  skillAoeType          = 0;
    std::uint32_t skillAoeRange         = 0;
    float         skillAoeMinRange      = 0.0F;
    float         skillAoeConeAngle     = 0.0F;
    float         skillAoeRotateAngle   = 0.0F;
    std::uint8_t  skillAoeTarget        = 0;
    std::uint8_t  skillCastType         = 0;
    std::uint16_t skillNumHits          = 1;
    std::uint8_t  skillPositionBonus    = 0;
    std::uint32_t skillRangeWidth       = 0;
    std::uint8_t  skillComboStep        = 0;
    std::uint32_t skillComboId1         = 0;
    std::uint32_t skillComboId2         = 0;
    std::uint8_t  skillActionType       = 0;
    std::uint8_t  skillActionProperty   = 0;
    // Current target resource snapshot for Lua drains. Resource operations are
    // still recorded as owner-routed actions and applied by MapRuntime.
    std::uint32_t targetMp    = 0;
    std::uint32_t targetMpMax = 0;
    std::uint32_t targetTp    = 0;
    // Filled for a mob's command, whose target table has no live handle.
    std::uint32_t targetHp    = 0;
    std::uint32_t targetHpMax = 0;
    // A mob target's live statuses, so a dispel can find a buff to remove.
    std::vector<StatusEffect> targetStatusEffects;
    std::int32_t              sourceAttackModifier = 0;
    bool                      sourceIsNotorious    = false;
    // Blindside forces this victim's weaponskill critical.
    bool sourceForcedCritical = false;
    // Decoy forces this victim's hostile action to miss: no hit roll, no
    // status rider, and every swing of a multi-swing action misses.
    bool                      targetForcedMiss = false;
    std::vector<std::int32_t> sourceTraitIds;
    // Selected normal PGL status chance applies after its positional hook.
    double        skillStatusChanceModifier = 0.0;
    bool          skillStatusImmune         = false;
    bool          gigantoadBehavior         = false;
    bool          gladiatorStatus           = false;
    bool          targetFacingGazeSource    = false;
    std::uint16_t sourceIntelligence        = 0;
    // Physical attacker inputs. Attack is the equipment projection only.
    std::uint16_t sourceStrength      = 0;
    std::uint16_t sourceAttack        = 0;
    std::uint16_t sourceDexterity     = 0;
    std::uint32_t sourceWeaponDelayMs = 0;
    // Mob pool combat_dmg_mult; 1 for players.
    double sourceCombatDamageMultiplier = 1.0;
    // Player defender parry and block inputs; zero for mob defenders.
    bool         targetAegisBoon      = false;
    bool         targetForesight      = false;
    bool         targetFeatherfoot    = false;
    std::int32_t targetRawEvadeRate   = 0;
    bool         targetCanBlock       = false;
    std::int32_t targetBlockRate      = 0;
    std::int32_t targetBlockReduction = 0;
    std::int32_t targetParry          = 0;
    std::int32_t targetRawParryRate   = 0;
    std::int32_t targetRawBlockRate   = 0;
    // Physical stat-ratio and mitigation inputs. Class ids are the player
    // main class (0 for a mob), the attributes are the live projections.
    std::uint16_t sourceClassId   = 0;
    std::uint16_t sourceVitality  = 0;
    std::uint16_t sourceMind      = 0;
    std::uint16_t sourcePiety     = 0;
    std::uint16_t targetClassId   = 0;
    std::uint16_t targetDexterity = 0;
    // Item-sheet ammo damage of the main-hand bow; only a player weaponskill
    // adds it to the weapon damage.
    std::uint16_t sourceWeaponAmmoDamagePower = 0;
    // A broken or unwearable main hand; its zero damage power is not missing data.
    bool sourceWeaponDisabled = false;
    // Targets resolved for this cast, so a pooled heal can share its total.
    std::uint16_t targetCount = 0;
    // Current and maximum HP of every target resolved for this cast, in
    // dispatch order and captured before any of them is healed, so a pooled
    // heal divides its total from the same snapshot on every dispatch.
    std::vector<std::uint32_t> aoeTargetHp;
    std::vector<std::uint32_t> aoeTargetMaxHp;
    // 1-based position of this dispatch's target in those lists; 0 when unset.
    std::uint16_t aoeTargetIndex = 0;
    // XZ yalms from the area center to the target's body surface; 0 when the body
    // covers the center or the command has no area.
    double        aoeTargetDistance     = 0.0;
    std::uint16_t sourceWeaponFrequency = 1;
    // Fire, Ice, Wind, Earth, Lightning, Water (actionProperty 5 through 10).
    std::array<double, 6> targetElementalAffinity{ 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };
    // Slow through Heavy, in modifier-id order 73 through 82.
    std::array<std::int32_t, 10> targetAilmentResistance{};
    // Mob target only, read before this hit adds its own enmity.
    bool targetHasSourceEnmity   = false;
    bool targetIsAttackingSource = false;
};

struct ActionResult
{
    std::uint32_t    targetActorId     = 0;
    ActionResolution resolution        = ActionResolution::Hit;
    std::uint16_t    amount            = 0;
    std::uint16_t    worldMasterTextId = 0;
    std::uint32_t    effectId          = 0;
    std::uint8_t     param             = 0;
    // Front=1, Right=2, Rear=4, Left=8; 0 means not a directional physical row.
    std::uint8_t                    hitDirection    = 0;
    std::uint8_t                    hitNum          = 1;
    bool                            hpAbsorb        = false;
    bool                            hasResultFields = false;
    bool                            noDamage        = false;
    bool                            landed          = false;
    double                          enmityModifier  = 1.0;
    std::optional<BattleForcedMove> forcedMove;
    std::uint16_t                   amountMitigated = 0;
    // Forced-move effect id bits, applied over effectId on the wire; 0 moves nothing.
    std::uint32_t moveBits = 0;
};

[[nodiscard]] protocol::map::CommandResult ToWireCommandResult(
    const ActionResult& result) noexcept;

[[nodiscard]] std::uint16_t PhysicalHitTextId(ActionResolution resolution) noexcept;

[[nodiscard]] std::uint32_t PhysicalHitEffectId(
    ActionResolution resolution,
    std::uint16_t    amount,
    std::uint32_t    defenderMaxHp) noexcept;

void PopulateHitFields(ActionResult& row, std::uint32_t defenderMaxHp) noexcept;

void PopulateHealFields(ActionResult& row, bool recipientIsCaster) noexcept;

} // namespace bahamut::map
