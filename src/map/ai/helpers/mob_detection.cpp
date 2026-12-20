#include "ai/helpers/mob_detection.h"

#include "data/enums/status_effect.h"
#include "map_session_container.h"
#include "mob/mob_registry.h"
#include "navigation/navmesh_provider.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bahamut::map
{
namespace
{

constexpr std::uint16_t kPlayerMoveStateRunning           = 2U;
constexpr std::uint16_t kPlayerMoveStateActive            = 3U;
constexpr double        kPassiveDetectionHeightLimitYalms = 8.0;
// Low-HP sensing requires strictly less than 75 percent HP.
constexpr std::uint64_t kLowHpDetectionPercent = 75U;
// Field mobs ignore players more than ten levels above them.
constexpr int kPassiveDetectionLevelGap = 10;

// The Stealth I-IV tooltips: "avoid enemies level 20 and below", then 30, 40, 50
// (xivl-client-data:derived/command_battle_params.csv:1607-1610).
[[nodiscard]] std::uint32_t stealthLevelCap(const CharacterCore& character)
{
    constexpr auto kFirstStealth = static_cast<std::uint32_t>(bahamut::StatusEffect::Stealth);
    constexpr auto kLastStealth  = static_cast<std::uint32_t>(bahamut::StatusEffect::StealthIv);
    std::uint32_t  cap           = 0U;
    for (const CharacterStatusEffect& row : character.statusEffects)
    {
        if (row.statusId >= kFirstStealth && row.statusId <= kLastStealth)
        {
            cap = std::max(cap, 20U + (row.statusId - kFirstStealth) * 10U);
        }
    }
    return cap;
}

[[nodiscard]] std::optional<ActorHandle> findPassiveTarget(
    const MapSessionContainer& sessions,
    const MobRegistry&         mobs,
    const MobState&            mob,
    bool                       useSight,
    bool                       useScent,
    bool                       useSound,
    bool                       useLowHp,
    bool                       useMagic,
    const NavmeshProvider*     navmesh)
{
    const double range = mob.detectionRangeYalms;
    if (!std::isfinite(range) || range < 0.0)
    {
        return std::nullopt;
    }

    const TargetFind           find(sessions, mobs, mob.actorId);
    const double               rangeSquared = range * range;
    const double               facingX      = std::sin(mob.position.rotation);
    const double               facingZ      = std::cos(mob.position.rotation);
    double                     nearest      = std::numeric_limits<double>::infinity();
    std::optional<ActorHandle> selected;

    for (const std::uint32_t sessionId : sessions.SessionIds())
    {
        const MapSession* session = sessions.GetSession(sessionId);
        if (session == nullptr || !session->character.has_value())
        {
            continue;
        }

        const std::optional<ActorHandle> target = find.FindSingleTarget(
            session->character->id,
            { TargetRelation::Hostile, TargetLife::Alive });
        if (!target.has_value())
        {
            continue;
        }

        const int levelGap = static_cast<int>(session->character->parameters.mainSkillLevel) -
                             static_cast<int>(mob.level);
        // Behest targets detect their roster at any level gap.
        if (levelGap > kPassiveDetectionLevelGap && mob.engageContentGroupId == 0)
        {
            continue;
        }
        if (const std::uint32_t stealthCap = stealthLevelCap(*session->character);
            stealthCap != 0U && static_cast<std::uint32_t>(mob.level) <= stealthCap)
        {
            continue;
        }

        const CharacterPosition& position = session->character->position;
        const double             deltaX   = position.x - mob.position.x;
        const double             deltaY   = position.y - mob.position.y;
        const double             deltaZ   = position.z - mob.position.z;
        if (std::abs(deltaY) > kPassiveDetectionHeightLimitYalms)
        {
            continue;
        }
        const double distanceSquared = deltaX * deltaX + deltaY * deltaY + deltaZ * deltaZ;
        if (!std::isfinite(distanceSquared) || distanceSquared > rangeSquared ||
            (selected && (distanceSquared > nearest ||
                          (distanceSquared == nearest && target->actorId >= selected->actorId))))
        {
            continue;
        }

        bool detected = useScent ||
                        (useMagic && session->activeBattleCommand.CurrentState() == BattleCommandState::Casting &&
                         session->activeBattleCommand.CurrentRequest().commandType == BattleCommandType::Magic &&
                         distanceSquared < rangeSquared);
        if (useLowHp && static_cast<std::uint64_t>(session->Hp()) * 100U <
                            static_cast<std::uint64_t>(session->HpMax()) * kLowHpDetectionPercent)
        {
            detected = true;
        }
        if (useSound && (session->moveState == kPlayerMoveStateRunning ||
                         session->moveState == kPlayerMoveStateActive))
        {
            detected = true;
        }
        if (useSight && !detected)
        {
            const double forward = deltaX * facingX + deltaZ * facingZ;
            // Loaded navmesh walls block sight-based detection; unobstructed sight aggro is
            // unauthenticated (xivl-captures:docs/combat-sight-detection-evidence.md).
            detected = std::isfinite(forward) && forward >= 0.0 &&
                       (navmesh == nullptr || !navmesh->HasNavmesh() ||
                        navmesh->HasLineOfSight(mob.position, position));
        }
        if (!detected)
        {
            continue;
        }

        if (!selected.has_value() || distanceSquared < nearest ||
            (distanceSquared == nearest && target->actorId < selected->actorId))
        {
            selected = *target;
            nearest  = distanceSquared;
        }
    }

    return selected;
}

} // namespace

std::optional<ActorHandle> FindPassiveDetectionTarget(
    const MapSessionContainer& sessions,
    const MobRegistry&         mobs,
    const MobState&            mob,
    const NavmeshProvider*     navmesh)
{
    const bool hasSight =
        HasMobBehaviorFlag(mob.behaviorFlags, MobBehaviorFlags::Sight);
    const bool hasScent =
        HasMobBehaviorFlag(mob.behaviorFlags, MobBehaviorFlags::Scent);
    const bool hasSound =
        HasMobBehaviorFlag(mob.behaviorFlags, MobBehaviorFlags::Sound);
    const bool hasLowHp =
        HasMobBehaviorFlag(mob.behaviorFlags, MobBehaviorFlags::LowHp);
    const bool hasMagic =
        HasMobBehaviorFlag(mob.behaviorFlags, MobBehaviorFlags::Magic);
    return findPassiveTarget(
        sessions,
        mobs,
        mob,
        hasSight || (!hasScent && !hasSound && !hasLowHp && !hasMagic),
        hasScent,
        hasSound,
        hasLowHp,
        hasMagic,
        navmesh);
}

} // namespace bahamut::map
