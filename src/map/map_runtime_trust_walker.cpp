// Trust walker: one navmesh step per combat tick toward the brain's goal.

#include "map_runtime.h"

#include "actor/player_speed_profile.h"
#include "battle/battle_command_state_machine.h"
#include "map_runtime_internal.h"
#include "map_runtime_movement.h"
#include "navigation/navmesh_provider.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <vector>

namespace bahamut::map
{
namespace
{

inline constexpr double        kFirstStepSeconds = 0.333;
inline constexpr double        kMaxStepSeconds   = 0.5;
inline constexpr double        kArrivalEpsilon   = 1e-3;
inline constexpr double        kClampEpsilon     = 1e-3;
inline constexpr double        kStuckDistance    = 0.5;
inline constexpr std::uint64_t kStuckMillis      = 3000U;
inline constexpr std::uint64_t kPathRetryMillis  = 1000U;
inline constexpr double        kFaceThresholdRad = 0.1;
inline constexpr double        kDirectLineSlack  = 0.05;
inline constexpr double        kDirectLineMaxDy  = 1.5;
inline constexpr std::uint16_t kMoveStateArrived = 0U;
inline constexpr std::uint16_t kMoveStateWalk    = 1U;
inline constexpr std::uint16_t kMoveStateRun     = 2U;

double Horizontal(const CharacterPosition& a, const CharacterPosition& b) noexcept
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

double Horizontal(const CharacterPosition& a, const trust::Vec3& b) noexcept
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

double FacingTo(const double fromX, const double fromZ, const double toX, const double toZ) noexcept
{
    return std::atan2(toX - fromX, toZ - fromZ);
}

double AngleDelta(const double a, const double b) noexcept
{
    return std::abs(std::remainder(a - b, 2.0 * std::numbers::pi));
}

float StepSpeed(const MapSession& trust, const std::uint16_t moveState)
{
    const PlayerSpeedProfile speed = ProjectPlayerSpeedProfile(
        trust.speedProfile, StatusPlayerSpeedMultiplier(*trust.character, trust.speedMultiplier));
    switch (moveState)
    {
        case kMoveStateWalk:
            return speed.walk;
        case kMoveStateRun:
            return speed.run;
        default:
            return speed.active;
    }
}

} // namespace

void MapRuntime::StepTrust(MapSession& trust, const trust::Memory& memory, const std::uint64_t nowMillis)
{
    if (!trust.character.has_value())
    {
        return;
    }
    TrustWalkState& walk = trustWalk_[trust.sessionId];

    const double dt = walk.lastStepMillis == 0U ? kFirstStepSeconds
                      : nowMillis > walk.lastStepMillis
                          ? std::min(kMaxStepSeconds, static_cast<double>(nowMillis - walk.lastStepMillis) / 1000.0)
                          : 0.0;
    // A clock that moved backwards restarts the step and retry anchors instead of freezing them.
    if (walk.lastStepMillis > nowMillis)
    {
        walk.pathRetryAtMillis = 0U;
        walk.stuckSinceMillis  = 0U;
    }
    walk.lastStepMillis = nowMillis;

    const CharacterPosition start = trust.character->position;
    const auto              stop  = [&](const double rotation, const bool clearStuck = true)
    {
        if (trust.moveState != kMoveStateArrived || AngleDelta(rotation, start.rotation) > kFaceThresholdRad)
        {
            static_cast<void>(MoveTrust(trust.sessionId, start, static_cast<float>(rotation), kMoveStateArrived));
        }
        if (clearStuck)
        {
            walk.stuckSinceMillis = 0U;
        }
    };

    const bool casting = trust.activeBattleCommand.CurrentState() == BattleCommandState::Casting;
    if (casting && memory.goal.has_value() && memory.goal->interruptsCast)
    {
        // Getting out comes first: drop the cast so the step below can move; viewers see the cancel.
        std::vector<protocol::SubPacket> sends;
        CancelPlayerBattleCommand(trust, sends, nowMillis);
        if (!sends.empty())
        {
            MirrorPeerVisibleSends(trust.sessionId, sends);
        }
    }
    if (trust.IsKO() || trust.activeBattleCommand.CurrentState() == BattleCommandState::Casting || !memory.goal.has_value())
    {
        stop(start.rotation);
        return;
    }

    const trust::MoveGoal& goal = *memory.goal;
    const double           dist = Horizontal(start, goal.point);
    if (dist <= goal.stopRing + kArrivalEpsilon)
    {
        double rotation = start.rotation;
        if (goal.faceActorId != 0U)
        {
            std::optional<CharacterPosition> faced;
            if (const MapSession* session = sessions_.GetSession(goal.faceActorId); session != nullptr && session->character.has_value())
            {
                faced = session->character->position;
            }
            else if (const MobState* mob = Mobs().Get(goal.faceActorId); mob != nullptr)
            {
                faced = mob->position;
            }
            if (faced.has_value() && Horizontal(start, *faced) > kArrivalEpsilon)
            {
                rotation = FacingTo(start.x, start.z, faced->x, faced->z);
            }
        }
        if (goal.faceActorId == 0U && goal.hasFaceRotation)
        {
            rotation = goal.faceRotation;
        }
        stop(rotation);
        return;
    }

    // Stuck: it should be moving but has not left a 0.5 yalm circle for 3 s.
    if (walk.stuckSinceMillis == 0U || Horizontal(start, walk.stuckAnchor) >= kStuckDistance)
    {
        walk.stuckAnchor      = { start.x, start.y, start.z };
        walk.stuckSinceMillis = nowMillis;
    }
    else if (nowMillis >= walk.stuckSinceMillis && nowMillis - walk.stuckSinceMillis >= kStuckMillis)
    {
        static_cast<void>(WarpTrustToLeader(trust, nowMillis));
        return;
    }

    if (dt <= 0.0 || nowMillis < walk.pathRetryAtMillis)
    {
        return;
    }

    const NavmeshProvider&  navmesh = Movement().Navmeshes().ProviderForZone(trust.character->currentZoneId);
    const CharacterPosition target{ goal.point.x, goal.point.y, goal.point.z, start.rotation };
    // A clear straight line needs no route: the usual case when the slot moves with the leader.
    // Only on one floor: a horizontal ray can look clear between a ramp's two levels.
    const auto destination = navmesh.HasNavmesh() ? navmesh.SnapToGround(target) : std::nullopt;
    const bool sameFloor   = std::abs(target.y - start.y) < kDirectLineMaxDy && destination.has_value() &&
                             std::abs(destination->y - start.y) < kDirectLineMaxDy;
    const bool directLine  = sameFloor && navmesh.ClearanceTowards(start, target) >= dist - kDirectLineSlack;
    const auto path        = directLine ? std::vector<CharacterPosition>{ target }
                                        : navmesh.GetPathInRange(
                                              start, target, 0.0, std::numeric_limits<std::size_t>::max(), goal.stopRing);
    if (path.empty())
    {
        walk.pathRetryAtMillis = nowMillis + kPathRetryMillis;
        // The stuck timer keeps running so a goal with no path still reaches the warp.
        stop(FacingTo(start.x, start.z, target.x, target.z), false);
        return;
    }

    // Stop where the path first enters the ring around the goal; a partial path may end inside
    // it already, so the ring is found geometrically rather than subtracted from the length.
    const double ringEntry = [&]
    {
        const double      ring     = std::max(0.0, goal.stopRing - 0.01);
        double            length   = 0.0;
        CharacterPosition previous = start;
        for (const CharacterPosition& point : path)
        {
            const double dx      = point.x - previous.x;
            const double dz      = point.z - previous.z;
            const double segment = std::hypot(dx, dz);
            const double fx      = previous.x - goal.point.x;
            const double fz      = previous.z - goal.point.z;
            if (std::hypot(fx, fz) <= ring)
            {
                return length;
            }
            if (segment > 1e-6)
            {
                // |previous + t * d - goal| = ring, smallest t in [0, 1].
                const double a    = segment * segment;
                const double b    = 2.0 * (fx * dx + fz * dz);
                const double c    = fx * fx + fz * fz - ring * ring;
                const double disc = b * b - 4.0 * a * c;
                if (disc >= 0.0)
                {
                    const double t = (-b - std::sqrt(disc)) / (2.0 * a);
                    if (t >= 0.0 && t <= 1.0)
                    {
                        return length + t * segment;
                    }
                }
            }
            length += segment;
            previous = point;
        }
        return length;
    }();
    const double allowed = std::min(static_cast<double>(StepSpeed(trust, goal.moveState)) * dt, ringEntry);
    if (allowed <= 0.0)
    {
        stop(FacingTo(start.x, start.z, target.x, target.z));
        return;
    }

    const bool        hasMesh   = navmesh.HasNavmesh();
    double            remaining = allowed;
    CharacterPosition current   = start;
    for (const CharacterPosition& point : path)
    {
        const double segment = Horizontal(current, point);
        if (segment <= 1e-6)
        {
            continue;
        }
        const double      take = std::min(remaining, segment);
        const double      t    = take / segment;
        CharacterPosition requested{
            current.x + (point.x - current.x) * t,
            current.y + (point.y - current.y) * t,
            current.z + (point.z - current.z) * t,
            current.rotation
        };
        if (hasMesh)
        {
            const std::optional<CharacterPosition> reached = navmesh.MoveAlongSurface(current, requested);
            if (!reached.has_value())
            {
                break;
            }
            const bool clamped = Horizontal(*reached, requested) > kClampEpsilon;
            current            = *reached;
            if (clamped)
            {
                break;
            }
        }
        else
        {
            current = requested;
        }
        remaining -= take;
        if (take < segment || remaining <= 1e-9)
        {
            break;
        }
    }
    if (!hasMesh)
    {
        if (const auto snapped = navmesh.SnapToGround(current); snapped.has_value())
        {
            current.y = snapped->y;
        }
    }

    if (Horizontal(current, start) <= 1e-6)
    {
        return;
    }
    const double travel  = FacingTo(start.x, start.z, current.x, current.z);
    const bool   arrived = Horizontal(current, goal.point) <= goal.stopRing + kArrivalEpsilon;
    current.rotation     = travel;
    static_cast<void>(MoveTrust(trust.sessionId, current, static_cast<float>(travel), arrived ? kMoveStateArrived : goal.moveState));
}

bool MapRuntime::WarpTrustToLeader(MapSession& trust, const std::uint64_t nowMillis)
{
    const MapSession* leader = sessions_.GetSession(trust.clientlessLeaderSessionId);
    if (leader == nullptr || !leader->character.has_value() ||
        leader->character->currentZoneId != trust.character->currentZoneId)
    {
        return false;
    }

    const CharacterPosition& at        = leader->character->position;
    const trust::Terrain     terrain   = TrustTerrain(*leader);
    const auto               standable = [&](const trust::Vec3& point) -> std::optional<trust::Vec3>
    {
        // Without a mesh every point is standable; with one the point must snap to it.
        return terrain.standable ? terrain.standable(point) : std::optional<trust::Vec3>(point);
    };

    // The trust's role-ordered formation place, else the leader's own position; never off the mesh.
    std::optional<trust::Vec3> placed;
    if (const auto formation = trustFormations_.find(trust.clientlessLeaderSessionId); formation != trustFormations_.end())
    {
        double radius = 0.0;
        placed        = standable(formation->second.MovingSlot(formation->second.RankOf(trust.character->id), terrain, radius));
    }
    if (!placed.has_value())
    {
        placed = standable(trust::Vec3{ at.x, at.y, at.z });
    }
    if (!placed.has_value())
    {
        return false;
    }
    const CharacterPosition slot{ placed->x, placed->y, placed->z, at.rotation };
    if (!MoveTrust(trust.sessionId, slot, static_cast<float>(at.rotation), kMoveStateArrived))
    {
        return false;
    }

    TrustWalkState& walk   = trustWalk_[trust.sessionId];
    walk.lastStepMillis    = nowMillis;
    walk.stuckAnchor       = { slot.x, slot.y, slot.z };
    walk.stuckSinceMillis  = 0U;
    walk.pathRetryAtMillis = 0U;
    return true;
}

} // namespace bahamut::map
