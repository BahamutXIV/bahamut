// Trust encounter plumbing: the trust's duty hints and the telegraphs of mob casts in progress,
// read into the brain's view.

#include "map_runtime.h"

#include "actor/character_state.h"
#include "ai/trust/trust_brain.h"
#include "battle/battle_command_registry.h"
#include "battle/battle_command_target_policy.h"
#include "content/content_state.h"
#include "map_runtime_internal.h"
#include "mob/mob_behavior.h"
#include "mob/mob_state.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

// Mob casts farther than this from the trust are not telegraphs it needs to read.
inline constexpr double kHazardMobRange = 40.0;
// Half angle of the radial cone behavior commands use (mob_geometry InRadialCone).
inline constexpr double kRadialConeHalfAngle = std::numbers::pi * 0.125;

[[nodiscard]] trust::Vec3 PointOf(const CharacterPosition& position) noexcept
{
    return { position.x, position.y, position.z };
}

[[nodiscard]] double FacingTo(const double fromX, const double fromZ, const double toX, const double toZ) noexcept
{
    return std::atan2(toX - fromX, toZ - fromZ);
}

[[nodiscard]] std::uint64_t ScopeIdOf(const MobState& mob) noexcept
{
    return mob.owningSessionId != 0U ? (static_cast<std::uint64_t>(mob.owningSessionId) << 32) | mob.owningContentAreaId : 0U;
}

trust::Hazard MakeCircle(const CharacterPosition& centre, const double radius)
{
    trust::Hazard hazard;
    hazard.shape  = trust::HazardShape::Circle;
    hazard.a      = PointOf(centre);
    hazard.radius = radius;
    return hazard;
}

trust::Hazard MakeCone(const CharacterPosition& apex, const double facing, const double halfAngle, const double reach)
{
    trust::Hazard hazard;
    hazard.shape     = trust::HazardShape::Cone;
    hazard.a         = PointOf(apex);
    hazard.facing    = facing;
    hazard.halfAngle = halfAngle;
    hazard.radius    = reach;
    return hazard;
}

// A box from `startOffset` to `endOffset` yalms along `facing` from the origin, `width` wide, as a lane.
trust::Hazard MakeLane(const CharacterPosition& origin, const double facing, const double startOffset, const double endOffset, const double width)
{
    const double  dx = std::sin(facing);
    const double  dz = std::cos(facing);
    trust::Hazard hazard;
    hazard.shape  = trust::HazardShape::Line;
    hazard.a      = { origin.x + dx * startOffset, origin.y, origin.z + dz * startOffset };
    hazard.b      = { origin.x + dx * endOffset, origin.y, origin.z + dz * endOffset };
    hazard.radius = width / 2.0;
    return hazard;
}

} // namespace

void MapRuntime::FillTrustEncounter(const MapSession& trust, trust::View& view, const std::uint64_t nowMillis) const
{
    const CharacterCore& character = *trust.character;
    const std::uint64_t  scopeId   = character.currentContentInstanceId;

    // The trust is no participant, so FindCurrentContentArea finds nothing for it: the area comes
    // from the stamp, whose high half is the owner session.
    const MapContentAreaState* area = nullptr;
    if (scopeId != 0U)
    {
        if (const MapSession* owner = sessions_.GetSession(static_cast<std::uint32_t>(scopeId >> 32)); owner != nullptr)
        {
            const MapContentAreaState* candidate = FindContentArea(*owner, static_cast<std::uint32_t>(scopeId & 0xFFFFFFFFU));
            if (candidate != nullptr && !candidate->isFinished && candidate->ownerSessionId == owner->sessionId &&
                ContentInstanceIdOf(*candidate) == scopeId && character.currentPrivateArea == candidate->areaName)
            {
                area = candidate;
            }
        }
    }

    const auto isEnemy = [this](const MobState& mob)
    {
        if (mob.allegiance.has_value() || mob.isHostile || mob.owningSessionId == 0U)
        {
            return TargetingAllegianceForMob(mob) == kEnemyTargetingAllegiance;
        }
        // A content mob without an allegiance is as hostile as its roster row says.
        const MapSession*          owner = sessions_.GetSession(mob.owningSessionId);
        const MapContentAreaState* owned = owner != nullptr ? FindContentArea(*owner, mob.owningContentAreaId) : nullptr;
        if (owned == nullptr)
        {
            return false;
        }
        const auto actor = std::find_if(owned->spawnedActors.begin(), owned->spawnedActors.end(), [&mob](const MapContentActorState& entry)
                                        {
                                            return entry.actorId == mob.actorId && entry.isBattleNpc;
                                        });
        return actor != owned->spawnedActors.end() && actor->isHostile;
    };

    // A source out of play (vanished boss, untargetable helper) casts nothing a trust should read;
    // the script's own hints cover those mechanics.
    const auto outOfPlay = [this](const MobState& mob)
    {
        if (!mob.isAttackable)
        {
            return true;
        }
        const MapSession*          owner = mob.owningSessionId != 0U ? sessions_.GetSession(mob.owningSessionId) : nullptr;
        const MapContentAreaState* owned = owner != nullptr ? FindContentArea(*owner, mob.owningContentAreaId) : nullptr;
        if (owned == nullptr)
        {
            return false;
        }
        const auto actor = std::find_if(owned->spawnedActors.begin(), owned->spawnedActors.end(), [&mob](const MapContentActorState& entry)
                                        {
                                            return entry.actorId == mob.actorId && entry.isBattleNpc;
                                        });
        return actor != owned->spawnedActors.end() && actor->targetable.has_value() && !*actor->targetable;
    };

    // Script hints: live hazards and the encounter state.
    if (area != nullptr)
    {
        const ContentTrustHints& hints = area->trustHints;
        for (const ContentTrustHazard& entry : hints.hazards)
        {
            if (!hints.HazardLive(entry, nowMillis))
            {
                continue;
            }
            trust::Hazard hazard;
            hazard.shape        = entry.line ? trust::HazardShape::Line : trust::HazardShape::Circle;
            hazard.a            = { entry.x1, character.position.y, entry.z1 };
            hazard.b            = { entry.x2, character.position.y, entry.z2 };
            hazard.radius       = entry.radius;
            hazard.endsAtMillis = entry.endsAtMillis;
            view.hazards.push_back(hazard);
        }

        if (hints.hasArena)
        {
            trust::EncounterView& encounter = view.encounter;
            encounter.active                = true;
            encounter.arenaCenter           = { hints.arenaX, character.position.y, hints.arenaZ };
            encounter.arenaRadius           = hints.arenaRadius;
            encounter.bossRing              = hints.bossRing;
            encounter.avoidedCommands       = hints.avoidedCommandIds;
            encounter.retreatRadius         = nowMillis < hints.retreatUntilMillis ? hints.retreatRadius : 0.0;
            encounter.gathering             = nowMillis < hints.gatherUntilMillis;
            encounter.gatherRecovery        = encounter.gathering && hints.gatherRecover;
            encounter.gatherEndsAtMillis    = encounter.gathering ? hints.gatherUntilMillis : 0U;

            // The encounter's living enemies. A helper cannot be attacked at all, but a boss
            // that vanished between moves keeps its enmity and stays one of them.
            std::uint32_t bossHp = 0U;
            for (const std::uint32_t mobId : mobs_.MobIds())
            {
                const MobState* mob = mobs_.Get(mobId);
                if (mob == nullptr || mob->owningSessionId != area->ownerSessionId || mob->owningContentAreaId != area->contentAreaId ||
                    mob->IsKO() || mob->hp == 0U || !isEnemy(*mob) || (!mob->isAttackable && !mob->keepsEnmityWhileUnattackable))
                {
                    continue;
                }
                encounter.fightOn = encounter.fightOn || mob->currentAIState == MobAIState::Aggro || mob->currentAIState == MobAIState::Engaged;
                if (std::find(hints.priorityActorIds.begin(), hints.priorityActorIds.end(), mobId) != hints.priorityActorIds.end())
                {
                    encounter.priorityTargets.push_back(mobId);
                }
                else if (mob->hpMax > bossHp)
                {
                    bossHp                = mob->hpMax;
                    encounter.bossActorId = mobId;
                }
            }
        }
    }

    // Hazards from the casts hostile mobs have under way: the shape of the command's area
    // where it resolves, going off when the cast completes.
    const CharacterPosition trustPosition = character.position;
    for (const std::uint32_t mobId : mobs_.MobIds())
    {
        const MobState* mob = mobs_.Get(mobId);
        if (mob == nullptr || (!mob->activeSkillRequest.has_value() && !(mob->casting && mob->activeSpellRequest.has_value())) ||
            mob->IsKO() || mob->zoneId != character.currentZoneId || ScopeIdOf(*mob) != scopeId ||
            std::hypot(mob->position.x - trustPosition.x, mob->position.z - trustPosition.z) > kHazardMobRange || !isEnemy(*mob) || outOfPlay(*mob))
        {
            continue;
        }

        const bool          isSkill = mob->activeSkillRequest.has_value();
        const std::uint32_t command = isSkill ? mob->activeSkillRequest->commandId : mob->spellId;
        const std::uint64_t endsAt  = isSkill ? mob->skillResolveMillis : mob->castStartMs + mob->castMs;
        // The brain thinks before the mob tick of the same clock, so a request that is still
        // pending at its deadline is kept until the tick resolves it.
        const std::optional<BattleCommandSpec> spec = battleCommandRegistry_.Lookup(static_cast<std::uint16_t>(command));
        // A behavior's own area (Ranine Stare, Livid Lap and the like) needs no catalog area. A spell
        // only warns when it harms its target's side; a mob's heal has an area too.
        const MobBehaviorCommand* const behavior = isSkill ? MobBehaviors().AdmittedCommand(*mob, command) : nullptr;
        const bool                      ownArea  = behavior != nullptr && behavior->area.shape != MobBehaviorAreaShape::None;
        if (!spec.has_value() || (!ownArea && (spec->aoeType == 0U || spec->aoeRange == 0U)) ||
            (!isSkill && ResolveBattleCommandTargetPolicy(*spec) != BattleCommandTargetPolicy::HostileAlive))
        {
            continue;
        }

        const std::uint32_t              targetId = isSkill                       ? mob->activeSkillRequest->targetActorId
                                                    : mob->castTarget.has_value() ? mob->castTarget->actorId
                                                                                  : 0U;
        std::optional<CharacterPosition> targetPosition;
        if (const MobState* targetMob = mobs_.Get(targetId); targetMob != nullptr)
        {
            targetPosition = targetMob->position;
        }
        else if (const MapSession* targetSession = sessions_.FindSessionByCharacterId(targetId);
                 targetSession != nullptr && targetSession->character.has_value())
        {
            targetPosition = targetSession->character->position;
        }

        const double reach = static_cast<double>(spec->aoeRange);
        // A shape centred on the target moves with it, so the target itself cannot step out of it.
        const bool targetIsTrust = targetId == character.id;

        std::optional<trust::Hazard> shape;
        if (isSkill && mob->activeSkillRequest->hasAoeOrigin && !mob->activeSkillRequest->validCasterHandle.has_value() &&
            !(behavior != nullptr && behavior->queuedOrigin) && spec->commandType == BattleCommandType::WeaponSkill && spec->aoeType >= 1U && spec->aoeType <= 3U &&
            spec->aoeRange > 0U)
        {
            // A script's ground blast lands where it was aimed.
            const BattleCommandRequest& request = *mob->activeSkillRequest;
            const CharacterPosition     origin{ request.aoeOriginX, request.aoeOriginY, request.aoeOriginZ, request.aoeOriginFacing };
            if (spec->aoeType == 1U)
            {
                shape = MakeCircle(origin, reach);
            }
            else if (spec->aoeType == 2U)
            {
                shape = MakeCone(origin, request.aoeOriginFacing, static_cast<double>(spec->aoeConeAngle) * std::numbers::pi / 2.0, reach);
            }
            else
            {
                shape = MakeLane(origin, request.aoeOriginFacing, 0.0, reach, static_cast<double>(spec->rangeWidth));
            }
        }
        else if (behavior != nullptr && behavior->area.shape == MobBehaviorAreaShape::RadialCone)
        {
            const double facing = behavior->faceTarget && targetPosition.has_value()
                                      ? FacingTo(mob->position.x, mob->position.z, targetPosition->x, targetPosition->z)
                                      : mob->position.rotation;
            shape               = MakeCone(mob->position, facing, kRadialConeHalfAngle, behavior->area.radius);
        }
        else if (behavior != nullptr && behavior->area.shape == MobBehaviorAreaShape::TargetCircle)
        {
            if (targetPosition.has_value() && !targetIsTrust)
            {
                shape = MakeCircle(*targetPosition, behavior->area.radius);
            }
        }
        else if (behavior != nullptr && behavior->area.shape == MobBehaviorAreaShape::CatalogCone && spec->aoeType == 2U &&
                 spec->aoeRange > 0U)
        {
            if (targetPosition.has_value())
            {
                shape = MakeCone(
                    mob->position,
                    FacingTo(mob->position.x, mob->position.z, targetPosition->x, targetPosition->z),
                    static_cast<double>(spec->aoeConeAngle) * std::numbers::pi / 2.0,
                    reach);
            }
        }
        else if (spec->aoeType == 1U && spec->aoeRange > 0U)
        {
            if (spec->aoeTarget == 1U)
            {
                shape = MakeCircle(mob->position, reach);
            }
            else if (targetPosition.has_value() && !targetIsTrust)
            {
                shape = MakeCircle(*targetPosition, reach);
            }
        }
        else if (spec->aoeType == 3U && spec->aoeRange > 0U)
        {
            const std::optional<CharacterPosition> centre = spec->aoeTarget == 1U ? std::optional<CharacterPosition>(mob->position) : targetPosition;
            if (centre.has_value() && (spec->aoeTarget == 1U || !targetIsTrust))
            {
                shape = MakeLane(
                    *centre,
                    centre->rotation + static_cast<double>(spec->aoeRotateAngle) * std::numbers::pi,
                    static_cast<double>(spec->aoeMinRange),
                    reach,
                    static_cast<double>(spec->rangeWidth));
            }
        }
        if (!shape.has_value())
        {
            continue;
        }
        shape->heightBand    = static_cast<double>(spec->rangeHeight);
        shape->endsAtMillis  = endsAt;
        shape->sourceActorId = mobId;
        view.hazards.push_back(*shape);
    }
}

} // namespace bahamut::map
