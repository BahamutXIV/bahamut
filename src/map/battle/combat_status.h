#pragma once

#include "actor/status_effect_container.h"
#include "battle/battle_command_request.h"
#include "data/enums/status_effect.h"

#include <algorithm>
#include <cstdint>
#include <span>

namespace bahamut::map
{

struct MapSession;
struct MapLuaItemEntry;
class IMapLuaRuntime;

[[nodiscard]] std::uint64_t PlayerWeaponAttackDelay(
    const MapSession& session, const IMapLuaRuntime* luaRuntime);

[[nodiscard]] std::uint64_t PlayerWeaponAttackDelay(
    const MapSession& session, std::span<const MapLuaItemEntry> items);

[[nodiscard]] inline const StatusEffect* FindCombatStatus(const StatusEffectContainer& statuses, std::uint32_t fullId)
{
    const auto* effect = statuses.Get(ToEffectId(fullId));
    return effect ? effect : statuses.Get(ToEffectId(fullId - kCharacterStatusEffectIdBase));
}

enum class ControlPrevent : std::uint32_t
{
    Spell       = kStatusPreventSpell,
    WeaponSkill = kStatusPreventWeaponSkill,
    Ability     = kStatusPreventAbility,
    Attack      = kStatusPreventAttack,
    Movement    = kStatusPreventMovement,
    Turn        = kStatusPreventTurn,
    Target      = kStatusPreventUntarget,
};

// The statuses and their PREVENT_* bits come from the generated status table.
[[nodiscard]] inline bool ControlPrevents(
    const StatusEffectContainer& statuses, const ControlPrevent prevent, const std::uint64_t nowMs = 0U)
{
    for (const auto& entry : kStatusControlPrevents)
    {
        const auto* effect = FindCombatStatus(statuses, entry.id);
        if ((entry.flags & static_cast<std::uint32_t>(prevent)) != 0U &&
            effect != nullptr && !effect->IsExpired(nowMs))
        {
            return true;
        }
    }
    return false;
}

enum class PlayerMovementLock : std::uint8_t
{
    None,
    Position, // Bind: turning stays free.
    Full,
};

// Gate on client position reports. Daze is deliberately absent.
[[nodiscard]] inline PlayerMovementLock PlayerMovementLockFor(
    const StatusEffectContainer& statuses, const std::uint64_t nowMs)
{
    const auto live = [&](const bahamut::StatusEffect id)
    {
        const auto* effect = FindCombatStatus(statuses, static_cast<std::uint32_t>(id));
        return effect != nullptr && !effect->IsExpired(nowMs);
    };
    if (live(bahamut::StatusEffect::Stun) || live(bahamut::StatusEffect::Petrification) || live(bahamut::StatusEffect::Sleep))
    {
        return PlayerMovementLock::Full;
    }
    return live(bahamut::StatusEffect::Bind) && !live(bahamut::StatusEffect::EnduringMarch)
               ? PlayerMovementLock::Position
               : PlayerMovementLock::None;
}

// True when any live effect carries the flag. Unlike ControlPrevents, this
// scans the container's effects directly rather than a fixed status table.
[[nodiscard]] inline bool HasLiveStatusFlag(
    const StatusEffectContainer& statuses, const std::uint32_t flag, const std::uint64_t nowMillis)
{
    for (const auto& effect : statuses.Effects())
    {
        if (!effect.IsExpired(nowMillis) && effect.HasFlag(flag))
        {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline bool ControlPreventsCommand(
    const StatusEffectContainer& statuses, const BattleCommandType type, const std::uint64_t nowMs)
{
    switch (type)
    {
        case BattleCommandType::Magic:
            return ControlPrevents(statuses, ControlPrevent::Spell, nowMs);
        case BattleCommandType::WeaponSkill:
        case BattleCommandType::Range:
            return ControlPrevents(statuses, ControlPrevent::WeaponSkill, nowMs);
        case BattleCommandType::Ability:
            return ControlPrevents(statuses, ControlPrevent::Ability, nowMs);
        case BattleCommandType::AutoAttack:
            return ControlPrevents(statuses, ControlPrevent::Attack, nowMs);
        default:
            return false;
    }
}

inline constexpr std::uint32_t kDecoyStatusId  = static_cast<std::uint32_t>(bahamut::StatusEffect::Decoy);
inline constexpr std::uint32_t kDecoy2StatusId = static_cast<std::uint32_t>(bahamut::StatusEffect::Decoy2);

// Full id of the Decoy status a hostile action on this victim is forced to
// miss against, or 0 when none applies. Decoy covers ranged and magic actions;
// Enhanced Decoy adds melee (auto-attacks and non-ranged physical skills).
// Friendly actions never trigger either.
[[nodiscard]] inline std::uint32_t DecoyForcedMissStatusId(
    const StatusEffectContainer& victimStatuses,
    const BattleCommandType      type,
    const bool                   specRanged,
    const std::uint8_t           actionType,
    const bool                   attackerHostile,
    const std::uint64_t          nowMs)
{
    if (!attackerHostile)
    {
        return 0U;
    }
    constexpr std::uint8_t kPhysicalActionType = 1U;
    constexpr std::uint8_t kMagicActionType    = 2U;
    const bool             ranged              = type == BattleCommandType::Range || specRanged;
    const bool             magic               = type == BattleCommandType::Magic || actionType == kMagicActionType;
    const bool             melee               = type == BattleCommandType::AutoAttack ||
                                                 ((type == BattleCommandType::WeaponSkill || type == BattleCommandType::Ability) &&
                                                  actionType == kPhysicalActionType && !ranged);
    const auto             live                = [&](const std::uint32_t id)
    {
        const auto* effect = FindCombatStatus(victimStatuses, id);
        return effect != nullptr && !effect->IsExpired(nowMs);
    };
    if ((ranged || magic || melee) && live(kDecoy2StatusId))
    {
        return kDecoy2StatusId;
    }
    if ((ranged || magic) && live(kDecoyStatusId))
    {
        return kDecoyStatusId;
    }
    return 0U;
}

// CALIBRATION: the Attack percent a monster gains while it holds Berserk (223160).
inline constexpr std::uint32_t kMobBerserkAttackPercent = 30U;

// The factor a monster's statuses put on its Attack. It is read where damage is
// priced, so nothing is stored to reverse and a reapplication cannot stack. A
// monster's stat ratio is 1, so its combat_dmg_mult takes this factor.
[[nodiscard]] inline double MobAttackScale(const StatusEffectContainer& statuses, const std::uint64_t nowMillis)
{
    const auto* effect = FindCombatStatus(statuses, static_cast<std::uint32_t>(bahamut::StatusEffect::Berserk));
    return effect != nullptr && !effect->IsExpired(nowMillis) ? (100U + kMobBerserkAttackPercent) / 100.0 : 1.0;
}

inline constexpr std::uint64_t kStanceStackCap = 10U;

// Berserk and Rampage keep only a stack count in the status extra; their stat
// contributions derive from it at read time, so no modifier is stored or reversed.
[[nodiscard]] inline std::int32_t StanceStacks(const StatusEffectContainer& statuses, const bahamut::StatusEffect id)
{
    const auto* effect = FindCombatStatus(statuses, static_cast<std::uint32_t>(id));
    return effect ? static_cast<std::int32_t>(std::min(effect->extra, kStanceStackCap)) : 0;
}

[[nodiscard]] inline std::int32_t BerserkAttackModifier(const StatusEffectContainer& statuses)
{
    const auto* effect = FindCombatStatus(statuses, static_cast<std::uint32_t>(bahamut::StatusEffect::Berserk2));
    return StanceStacks(statuses, bahamut::StatusEffect::Berserk2) * (effect != nullptr && effect->tier >= 2U ? 24 : 20);
}

[[nodiscard]] inline std::int32_t BerserkDefenseModifier(const StatusEffectContainer& statuses)
{
    return -20 * StanceStacks(statuses, bahamut::StatusEffect::Berserk2);
}

[[nodiscard]] inline std::int32_t RampageParryModifier(const StatusEffectContainer& statuses)
{
    return 20 * StanceStacks(statuses, bahamut::StatusEffect::Rampage2);
}

[[nodiscard]] inline std::uint64_t StatusAdjustedAttackDelay(
    std::uint64_t base, const StatusEffectContainer& statuses, const std::int32_t delayModifier = 0)
{
    base             = static_cast<std::uint64_t>(std::max<std::int64_t>(
        1, static_cast<std::int64_t>(base) + delayModifier - 100 * StanceStacks(statuses, bahamut::StatusEffect::Rampage2)));
    const auto* slow = FindCombatStatus(statuses, static_cast<std::uint32_t>(bahamut::StatusEffect::Slow));
    if (slow)
    {
        // One active SP5 slot contributes; replace/loss/expiry removes that same
        // contribution without accumulating or reversing a second status store.
        const double magnitude = static_cast<double>(slow->magnitude);
        const double factor    = magnitude == 0.0 ? 0.15 : magnitude > 1.0 ? magnitude / 100.0
                                                                           : magnitude;
        base                   = static_cast<std::uint64_t>(static_cast<double>(base) * (1.0 + factor));
    }
    // Haste magnitude is an integer percent cut; the cap keeps the delay above zero.
    const auto* haste = FindCombatStatus(statuses, static_cast<std::uint32_t>(bahamut::StatusEffect::Haste));
    if (haste && haste->magnitude > 0U)
    {
        base = std::max<std::uint64_t>(1U, base * (100U - std::min<std::uint64_t>(haste->magnitude, 99U)) / 100U);
    }
    return base;
}

[[nodiscard]] inline bool IsPacified(const StatusEffectContainer& statuses)
{
    return FindCombatStatus(statuses, static_cast<std::uint32_t>(bahamut::StatusEffect::Pacification)) != nullptr;
}

[[nodiscard]] inline double ParalysisInterruptionChance(const StatusEffectContainer& statuses)
{
    const auto* effect = FindCombatStatus(statuses, static_cast<std::uint32_t>(bahamut::StatusEffect::Paralysis));
    if (!effect)
    {
        return 0.0;
    }
    const double magnitude = static_cast<double>(effect->magnitude);
    return std::clamp(magnitude == 0.0 ? 0.25 : magnitude > 1.0 ? magnitude / 100.0
                                                                : magnitude,
                      0.0,
                      1.0);
}

} // namespace bahamut::map
