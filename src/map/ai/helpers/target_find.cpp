#include "ai/helpers/target_find.h"

#include "battle/body_radius.h"
#include "battle/combat_status.h"
#include "map_runtime_internal.h"
#include "map_session_container.h"
#include "mob/mob_registry.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <numbers>
#include <string_view>

namespace bahamut::map
{

namespace
{

// A body is inside a circle when its surface reaches it: XZ distance less the
// body radius, within the height band.
[[nodiscard]] bool inArea(
    const CharacterPosition& position,
    const double             bodyRadius,
    const CharacterPosition& center,
    const double             radius,
    const double             height)
{
    return std::hypot(position.x - center.x, position.z - center.z) - bodyRadius <= radius &&
           std::abs(position.y - center.y) <= height;
}

} // namespace

struct TargetFind::Target
{
    ActorHandle                 handle;
    const MapSession*           session      = nullptr;
    const MobState*             mob          = nullptr;
    const MapSession*           owner        = nullptr;
    const MapContentAreaState*  area         = nullptr;
    const MapContentActorState* contentActor = nullptr;

    [[nodiscard]] const CharacterPosition& Position() const
    {
        return session != nullptr ? session->character->position : mob->position;
    }

    [[nodiscard]] double BodyRadius() const
    {
        return session != nullptr ? battle::BodyRadius(*session) : battle::BodyRadius(*mob);
    }

    [[nodiscard]] std::uint32_t ZoneId() const
    {
        return session != nullptr ? session->zoneId : mob->zoneId;
    }

    [[nodiscard]] std::uint64_t InstanceId() const
    {
        return session != nullptr ? session->character->currentContentInstanceId
               : area != nullptr  ? ContentScopeIdOf(*area)
                                  : 0;
    }

    [[nodiscard]] std::optional<std::string_view> PrivateArea() const
    {
        if (session != nullptr && session->character->currentPrivateArea.has_value())
        {
            return *session->character->currentPrivateArea;
        }
        if (area != nullptr && !area->inPlace)
        {
            return area->areaName;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::uint32_t PrivateAreaType() const
    {
        return session != nullptr ? session->character->currentPrivateAreaType
               : area != nullptr  ? (area->inPlace ? 0U : area->privateAreaType)
                                  : 0;
    }

    [[nodiscard]] bool IsDead() const
    {
        return session != nullptr ? session->IsKO() || session->Hp() == 0
                                  : mob->IsKO() || mob->hp == 0 ||
                                        (contentActor != nullptr && contentActor->isDefeated);
    }

    [[nodiscard]] std::uint32_t TargetingAllegiance() const
    {
        if (session != nullptr)
        {
            return kPlayerTargetingAllegiance;
        }
        if (!mob->allegiance.has_value() && contentActor != nullptr)
        {
            return contentActor->isHostile ? kEnemyTargetingAllegiance
                                           : kPlayerTargetingAllegiance;
        }
        return TargetingAllegianceForMob(*mob);
    }

    [[nodiscard]] bool IsAttackable() const
    {
        return mob == nullptr || mob->isAttackable;
    }
};

TargetFind::TargetFind(const MapSessionContainer& sessions, const MobRegistry& mobs, const std::uint32_t casterActorId)
: TargetFind(sessions, mobs, casterActorId, static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()))
{
}

TargetFind::TargetFind(const MapSessionContainer& sessions, const MobRegistry& mobs, const std::uint32_t casterActorId, const std::uint64_t nowMs)
: sessions_(sessions)
, mobs_(mobs)
, nowMs_(nowMs)
{
    if (const auto caster = Resolve(casterActorId); caster && caster->handle.generation != 0)
    {
        caster_ = caster->handle;
    }
}

std::optional<TargetFind::Target> TargetFind::Resolve(const std::uint32_t actorId) const
{
    if (const MapSession* session = sessions_.FindSessionByCharacterId(actorId);
        session != nullptr && session->character.has_value())
    {
        return Target{ { TargetKind::Player, actorId, session->registrationGeneration }, session };
    }

    const MobState* mob = mobs_.Get(actorId);
    if (mob == nullptr)
    {
        return std::nullopt;
    }

    Target target{ { TargetKind::Mob, actorId, mob->registrationGeneration }, nullptr, mob };
    if (mob->owningSessionId != 0)
    {
        target.owner = sessions_.GetSession(mob->owningSessionId);
        if (target.owner == nullptr)
        {
            return std::nullopt;
        }
        const auto area = std::find_if(target.owner->contentAreas.begin(), target.owner->contentAreas.end(), [mob](const MapContentAreaState& entry)
                                       {
                                           return entry.contentAreaId == mob->owningContentAreaId && !entry.isFinished;
                                       });
        if (area == target.owner->contentAreas.end())
        {
            return std::nullopt;
        }
        target.area      = &*area;
        const auto actor = std::find_if(area->spawnedActors.begin(), area->spawnedActors.end(), [actorId](const MapContentActorState& entry)
                                        {
                                            return entry.actorId == actorId && entry.isBattleNpc;
                                        });
        if (actor == area->spawnedActors.end())
        {
            return std::nullopt;
        }
        target.contentActor             = &*actor;
        target.handle.ownerGeneration   = target.owner->registrationGeneration;
        target.handle.contentGeneration = actor->registrationGeneration;
    }
    return target;
}

bool TargetFind::Valid(const Target& caster, const Target& target, const TargetFilter filter) const
{
    const bool self = caster.handle == target.handle;
    // An in-place run's enemies are visible to the zone, but only the run's party exchanges
    // hits with them: neither a player outside the run nor an enemy's area effect pairs across it.
    const auto outsideRun = [](const Target& enemy, const Target& other)
    {
        return enemy.area != nullptr && enemy.area->inPlace && other.session != nullptr &&
               !CharacterInContentScope(*other.session, *enemy.area);
    };
    // A Behest target exchanges hits only with its roster (patch 1.19 engagement rule).
    const auto outsideRoster = [](const Target& enemy, const Target& other)
    {
        return enemy.mob != nullptr && enemy.mob->engageContentGroupId != 0 && other.session != nullptr &&
               other.session->currentContentGroupId != enemy.mob->engageContentGroupId;
    };
    if (outsideRun(target, caster) || outsideRun(caster, target) || outsideRoster(target, caster) || outsideRoster(caster, target))
    {
        return false;
    }
    if (caster.handle != caster_ || target.handle.generation == 0 ||
        caster.ZoneId() != target.ZoneId() || caster.InstanceId() != target.InstanceId() ||
        caster.PrivateArea() != target.PrivateArea() || caster.PrivateAreaType() != target.PrivateAreaType() ||
        target.IsDead() != (filter.life == TargetLife::Dead) ||
        (!self && ControlPrevents(target.session != nullptr ? target.session->statusEffects : target.mob->statusEffects,
                                  ControlPrevent::Target,
                                  nowMs_)))
    {
        return false;
    }

    switch (filter.relation)
    {
        case TargetRelation::Any:
            return true;
        case TargetRelation::Self:
            return self;
        case TargetRelation::Friendly:
            return caster.TargetingAllegiance() == target.TargetingAllegiance();
        case TargetRelation::Hostile:
            return !self &&
                   caster.TargetingAllegiance() != target.TargetingAllegiance() &&
                   target.IsAttackable();
        case TargetRelation::AnyOther:
            return !self && target.IsAttackable();
    }
    return false;
}

std::optional<ActorHandle> TargetFind::FindSingleTarget(
    const std::uint32_t targetActorId, const TargetFilter filter) const
{
    if (!caster_)
    {
        return std::nullopt;
    }
    const auto caster = Resolve(caster_->actorId);
    const auto target = Resolve(targetActorId);
    if (!caster || !target || !Valid(*caster, *target, filter))
    {
        return std::nullopt;
    }
    return target->handle;
}

bool TargetFind::IsValidTarget(const ActorHandle target, const TargetFilter filter) const
{
    return FindSingleTarget(target.actorId, filter) == target;
}

void TargetFind::LimitAreaTargets(
    std::vector<ActorHandle>& targets, const CharacterPosition& center, const std::uint32_t primaryActorId) const
{
    const auto distance = [&](const ActorHandle& handle)
    {
        const auto target = Resolve(handle.actorId);
        if (!target)
        {
            return std::numeric_limits<double>::infinity();
        }
        const auto& position = target->Position();
        return std::hypot(position.x - center.x, position.y - center.y, position.z - center.z);
    };
    std::sort(targets.begin(), targets.end(), [&](const ActorHandle& left, const ActorHandle& right)
              {
                  if ((left.actorId == primaryActorId) != (right.actorId == primaryActorId))
                  {
                      return left.actorId == primaryActorId;
                  }
                  const double leftDistance  = distance(left);
                  const double rightDistance = distance(right);
                  return leftDistance != rightDistance ? leftDistance < rightDistance : left.actorId < right.actorId;
              });
    if (targets.size() > 8U)
    {
        targets.resize(8U);
    }
}

std::vector<ActorHandle> TargetFind::FindWithinBoxAtPosition(
    const CharacterPosition& origin, const TargetContext context, const double minDistance, const double maxDistance, const double width, const double height, const TargetFilter filter) const
{
    std::vector<ActorHandle> found;
    if (!caster_ || !std::isfinite(minDistance) || !std::isfinite(maxDistance) ||
        !std::isfinite(width) || !std::isfinite(height) || !std::isfinite(origin.rotation) ||
        minDistance < 0.0 || maxDistance < minDistance || width < 0.0 || height < 0.0)
    {
        return found;
    }
    const auto caster = Resolve(caster_->actorId);
    if (!caster)
    {
        return found;
    }
    const double facingX = std::sin(origin.rotation);
    const double facingZ = std::cos(origin.rotation);
    for (const auto id : Candidates(*caster, context))
    {
        const auto candidate = Resolve(id);
        if (!candidate || !Valid(*caster, *candidate, filter))
        {
            continue;
        }
        const auto&  position = candidate->Position();
        const double dx       = position.x - origin.x;
        const double dz       = position.z - origin.z;
        const double forward  = dx * facingX + dz * facingZ;
        const double side     = dx * facingZ - dz * facingX;
        // A body counts when its circle reaches the box, as in the area helpers.
        const double nearForward = std::clamp(forward, minDistance, maxDistance);
        const double nearSide    = std::clamp(side, -width / 2.0, width / 2.0);
        if (std::hypot(forward - nearForward, side - nearSide) <= candidate->BodyRadius() &&
            (height == 0.0 || std::abs(position.y - origin.y) <= height / 2.0))
        {
            found.push_back(candidate->handle);
        }
    }
    return found;
}

std::vector<std::uint32_t> TargetFind::Candidates(const Target& target, const TargetContext context) const
{
    std::vector<std::uint32_t> ids;
    if (context == TargetContext::Zone || context == TargetContext::Mobs)
    {
        ids = mobs_.MobIds();
        if (context == TargetContext::Zone)
        {
            for (const auto sessionId : sessions_.SessionIds())
            {
                const MapSession* session = sessions_.GetSession(sessionId);
                if (session != nullptr && session->character.has_value())
                {
                    ids.push_back(session->character->id);
                }
            }
        }
    }
    else
    {
        const MapSession* session = target.session != nullptr ? target.session : target.owner;
        if (session != nullptr && context == TargetContext::Party && session->currentParty)
        {
            ids = session->currentParty->memberActorIds;
        }
        // A solo target still forms a one-member context.
        ids.push_back(target.handle.actorId);
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    if (const auto primary = std::find(ids.begin(), ids.end(), target.handle.actorId); primary != ids.end())
    {
        std::rotate(ids.begin(), primary, primary + 1);
    }
    return ids;
}

std::vector<ActorHandle> TargetFind::FindWithinArea(
    const std::uint32_t targetActorId, const TargetContext context, const TargetOrigin origin, const double radius, const TargetFilter filter, const double height) const
{
    std::vector<ActorHandle> found;
    if (!std::isfinite(radius) || radius < 0 || !FindSingleTarget(targetActorId, filter))
    {
        return found;
    }
    const auto  caster  = Resolve(caster_->actorId);
    const auto  primary = Resolve(targetActorId);
    const auto& center  = origin == TargetOrigin::Caster ? caster->Position() : primary->Position();
    for (const auto id : Candidates(*primary, context))
    {
        const auto candidate = Resolve(id);
        if (!candidate || !Valid(*caster, *candidate, filter))
        {
            continue;
        }
        if (inArea(candidate->Position(), candidate->BodyRadius(), center, radius, height))
        {
            found.push_back(candidate->handle);
        }
    }
    return found;
}

std::vector<ActorHandle> TargetFind::FindWithinCone(
    const std::uint32_t targetActorId, const TargetContext context, const double distance, const double angle, const double height, const TargetFilter filter) const
{
    std::vector<ActorHandle> found;
    if (!std::isfinite(distance) || distance <= 0 || !std::isfinite(angle) ||
        angle <= 0 || angle >= std::numbers::pi || !std::isfinite(height) || height < 0 ||
        !FindSingleTarget(targetActorId, filter))
    {
        return found;
    }
    const auto   caster       = Resolve(caster_->actorId);
    const auto   primary      = Resolve(targetActorId);
    const auto&  center       = caster->Position();
    const double forwardLimit = distance * std::cos(angle / 2);
    const double slope        = std::tan(angle / 2);
    const double facingX      = std::sin(center.rotation);
    const double facingZ      = std::cos(center.rotation);
    for (const auto id : Candidates(*primary, context))
    {
        const auto candidate = Resolve(id);
        if (!candidate || !Valid(*caster, *candidate, filter))
        {
            continue;
        }
        const auto&  pos     = candidate->Position();
        const double dx      = pos.x - center.x;
        const double dz      = pos.z - center.z;
        const double forward = dx * facingX + dz * facingZ;
        const double side    = dx * facingZ - dz * facingX;
        const double r       = candidate->BodyRadius();
        if (forward >= -r && forward <= forwardLimit + r && std::abs(side) <= std::max(0.0, forward) * slope + r &&
            std::abs(pos.y - center.y) <= height)
        {
            found.push_back(candidate->handle);
        }
    }
    return found;
}

std::vector<ActorHandle> TargetFind::FindWithinAreaAtPosition(
    const CharacterPosition& center, const TargetContext context, const double radius, const TargetFilter filter, const double height) const
{
    std::vector<ActorHandle> found;
    if (!caster_ || !std::isfinite(radius) || radius < 0)
    {
        return found;
    }
    const auto caster = Resolve(caster_->actorId);
    if (!caster)
    {
        return found;
    }
    for (const auto id : Candidates(*caster, context))
    {
        const auto candidate = Resolve(id);
        if (!candidate || !Valid(*caster, *candidate, filter))
        {
            continue;
        }
        if (inArea(candidate->Position(), candidate->BodyRadius(), center, radius, height))
        {
            found.push_back(candidate->handle);
        }
    }
    return found;
}

std::vector<ActorHandle> TargetFind::FindWithinConeAtPosition(
    const CharacterPosition& origin, const double facing, const TargetContext context, const double distance, const double angle, const double height, const TargetFilter filter) const
{
    std::vector<ActorHandle> found;
    if (!caster_ || !std::isfinite(distance) || distance <= 0 || !std::isfinite(angle) ||
        angle <= 0 || angle >= std::numbers::pi || !std::isfinite(height) || height < 0 ||
        !std::isfinite(facing))
    {
        return found;
    }
    const auto caster = Resolve(caster_->actorId);
    if (!caster)
    {
        return found;
    }
    const double forwardLimit = distance * std::cos(angle / 2);
    const double slope        = std::tan(angle / 2);
    const double facingX      = std::sin(facing);
    const double facingZ      = std::cos(facing);
    for (const auto id : Candidates(*caster, context))
    {
        const auto candidate = Resolve(id);
        if (!candidate || !Valid(*caster, *candidate, filter))
        {
            continue;
        }
        const auto&  pos     = candidate->Position();
        const double dx      = pos.x - origin.x;
        const double dz      = pos.z - origin.z;
        const double forward = dx * facingX + dz * facingZ;
        const double side    = dx * facingZ - dz * facingX;
        const double r       = candidate->BodyRadius();
        if (forward >= -r && forward <= forwardLimit + r && std::abs(side) <= std::max(0.0, forward) * slope + r &&
            std::abs(pos.y - origin.y) <= height)
        {
            found.push_back(candidate->handle);
        }
    }
    return found;
}

} // namespace bahamut::map
