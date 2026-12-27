#pragma once

#include "ai/helpers/cone_area.h"
#include "battle_command_request.h"
#include "command/action_owner.h"
#include "command/command_acquisition.h"

#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

namespace bahamut::map
{

enum class BattleAoeTargetContext : std::uint8_t
{
    Default,
    Party,
};

// Target policy is independent of effect type.
enum class BattleCommandTargetPolicy : std::uint8_t
{
    Self          = 0,
    FriendlyAlive = 1,
    FriendlyKO    = 2,
    HostileAlive  = 3,
};

// Which actors an area circle admits: the caster's enemies, or every combatant in it.
enum class AoeRelation : std::uint8_t
{
    Hostile,
    AllCombatants,
};

struct BattleAoeOverride
{
    std::uint32_t          requiredTrait   = 0;
    bool                   onCombo         = false;
    std::uint8_t           shape           = 0;
    std::uint8_t           origin          = 0;
    BattleAoeTargetContext audience        = BattleAoeTargetContext::Default;
    bool                   snapshotAtQueue = true;
};

struct BattleCommandSpec
{
    BattleCommandType commandType = BattleCommandType::None;
    std::string       scriptName;
    std::uint16_t     tpCost        = 0;
    std::uint32_t     animationId   = 0;
    std::uint32_t     recastSeconds = 0;
    std::uint16_t     basePotency   = 0;
    std::uint16_t     mpCost        = 0;
    std::uint32_t     range         = 0;
    std::uint32_t     minRange      = 0;
    // Catalog best_range: the shortest gap at which the command can open a combo.
    std::uint32_t bestRange   = 0;
    std::uint32_t rangeHeight = 0;
    bool          isRanged    = false;
    // A status with main_target 31 is a self buff. Enemy commands use 768.
    std::uint32_t statusId       = 0;
    std::uint32_t statusDuration = 0;
    std::uint16_t mainTarget     = 0;
    // Client valid_target bitmask. Zero falls back to mainTarget and explicit
    // command overrides.
    std::uint16_t validTarget = 0;
    std::uint32_t castTimeMs  = 0;
    // Catalog animation_duration: how long the caster's model is busy with the result.
    std::uint32_t animationDurationMs = 0;
    std::uint8_t  castType            = 0;
    std::uint16_t numHits             = 1;
    std::uint8_t  positionBonus       = 0;
    std::uint32_t rangeWidth          = 0;
    std::uint8_t  aoeType             = 0;
    std::uint32_t aoeRange            = 0;
    float         aoeMinRange         = 0.0F;
    float         aoeConeAngle        = 0.0F;
    float         aoeRotateAngle      = 0.0F;
    std::uint8_t  aoeTarget           = 0;
    float         statusChance        = 0.0F;
    float         accuracyModifier    = 0.0F;
    std::uint32_t comboId1            = 0;
    std::uint32_t comboId2            = 0;
    std::uint8_t  comboStep           = 0;
    std::uint8_t  actionType          = 0;
    std::uint8_t  actionProperty      = 0;
    // Timing commands: the trigger the player must have met within the
    // window, as charaWork.battleTemp.timingCommandFlag index + 1 (1 miss,
    // 2 evade, 3 parry, 4 block). Zero means no condition.
    std::uint8_t                     procRequirement = 0;
    std::optional<BattleAoeOverride> aoeOverride;
    // Declared by the action's leaf script and generated with its route; see
    // docs/gameplay/combat-commands.md. Each member is optional metadata whose
    // default is the ordinary behavior.
    std::optional<BattleCommandTargetPolicy> targetPolicy;
    AoeRelation                              aoeRelation = AoeRelation::Hostile;
    // A held area-conversion status turns this single-target spell into an area.
    bool areaConversion = false;
    // The recast is the equipped weapon's delay, not the catalog seconds.
    bool recastFollowsWeaponDelay = false;
    // MP follows the spell cost curve of the caster's own class level, and the
    // command stays usable only while that class is the main one.
    bool ownClassScaledMp = false;
    // Nonzero: the command must record exactly one enmity cut of at most this
    // many points, from its selected hostile target toward the caster.
    std::uint16_t enmityCutMax = 0;
    // Enmity added to a player holder spreads to each hostile mob whose list
    // already holds that holder.
    bool partyEnmity = false;
    // A combo follow-up casts in half the time.
    bool comboHalvesCast = false;
    // The shot needs the equipped bow and its arrows, checked at cast and again at result.
    bool manualShot = false;
    // The command prices and paces from the equipped throwing weapon and keeps it.
    bool throwingWeapon = false;
    // Nonzero: the command removes this much of the caster's enmity from every
    // mob tracking the caster.
    std::uint16_t selfEnmityCut = 0;
    // Nonzero: the command adds this much flat enmity, split evenly across the
    // mobs engaged with the caster.
    std::uint16_t activationEnmity = 0;
};

// Copies a generated route and its declared metadata onto a spec read from the catalog.
inline void ApplyGeneratedSpec(BattleCommandSpec& target, const BattleCommandSpec& generated)
{
    target.scriptName               = generated.scriptName;
    target.targetPolicy             = generated.targetPolicy;
    target.aoeRelation              = generated.aoeRelation;
    target.areaConversion           = generated.areaConversion;
    target.recastFollowsWeaponDelay = generated.recastFollowsWeaponDelay;
    target.ownClassScaledMp         = generated.ownClassScaledMp;
    target.enmityCutMax             = generated.enmityCutMax;
    target.partyEnmity              = generated.partyEnmity;
    target.comboHalvesCast          = generated.comboHalvesCast;
    target.manualShot               = generated.manualShot;
    target.throwingWeapon           = generated.throwingWeapon;
    target.selfEnmityCut            = generated.selfEnmityCut;
    target.activationEnmity         = generated.activationEnmity;
}

// The catalog holds both angles as fractions of pi.
[[nodiscard]] inline ConeArea CatalogConeArea(const BattleCommandSpec& spec) noexcept
{
    return { static_cast<double>(spec.aoeRange),
             static_cast<double>(spec.aoeConeAngle) * std::numbers::pi,
             static_cast<double>(spec.aoeRotateAngle) * std::numbers::pi,
             static_cast<double>(spec.aoeMinRange) };
}

class BattleCommandRegistry
{
public:
    // Only battle definition owners may acquire battle execution state.
    bool Register(std::uint32_t commandId, BattleCommandSpec spec);

    [[nodiscard]] bool IsRegistered(std::uint32_t commandId) const noexcept
    {
        return entries_.contains(commandId);
    }

    [[nodiscard]] std::optional<BattleCommandSpec> Lookup(std::uint32_t commandId) const
    {
        const auto it = entries_.find(commandId);
        return it == entries_.end() ? std::nullopt : std::optional<BattleCommandSpec>(it->second);
    }

    [[nodiscard]] std::size_t Size() const noexcept
    {
        return entries_.size();
    }

private:
    std::unordered_map<std::uint32_t, BattleCommandSpec> entries_;
};

// Routes and declared metadata of every generated action that names a script; catalog values come from the database.
[[nodiscard]] BattleCommandRegistry MakeDeclaredBattleCommandRegistry();

} // namespace bahamut::map
