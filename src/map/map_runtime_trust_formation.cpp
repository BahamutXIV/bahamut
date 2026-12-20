// Trust formation plumbing: each leader's follow formation is stepped once per tick from the
// leader's and trusts' sessions, and the brain's view reads its goals and the trusts' melee slots.

#include "map_runtime.h"

#include "actor/character_state.h"
#include "ai/trust/trust_formation.h"
#include "map_runtime_internal.h"
#include "map_runtime_movement.h"
#include "navigation/navmesh_provider.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <unordered_set>
#include <vector>

namespace bahamut::map
{
namespace
{

// A standable point snaps to the mesh within this height of where it was asked for.
inline constexpr double kStandableMaxDy = 3.0;

[[nodiscard]] bool SameArea(const CharacterCore& first, const CharacterCore& second)
{
    return first.currentZoneId == second.currentZoneId &&
           first.currentPrivateArea == second.currentPrivateArea &&
           first.currentPrivateAreaType == second.currentPrivateAreaType &&
           first.currentContentInstanceId == second.currentContentInstanceId;
}

[[nodiscard]] trust::Vec3 ToVec3(const CharacterPosition& position) noexcept
{
    return { position.x, position.y, position.z };
}

[[nodiscard]] CharacterPosition ToPosition(const trust::Vec3& point) noexcept
{
    return CharacterPosition{ point.x, point.y, point.z, 0.0 };
}

[[nodiscard]] bool IsEngaged(const MapSession& session)
{
    return session.character->actorState == protocol::map::kSetActorStateActive && session.isAutoAttackEnabled &&
           session.attackTarget != protocol::map::kSetTargetNoAttackTarget;
}

} // namespace

trust::Terrain MapRuntime::TrustTerrain(const MapSession& trust) const
{
    trust::Terrain         terrain;
    const NavmeshProvider& provider = Movement().Navmeshes().ProviderForZone(trust.character->currentZoneId);
    terrain.clearanceTowards        = [&provider](const trust::Vec3& from, const trust::Vec3& to)
    {
        return provider.ClearanceTowards(ToPosition(from), ToPosition(to));
    };
    // Without a mesh every point is standable: the brain treats an empty function as open ground.
    if (provider.HasNavmesh())
    {
        terrain.standable = [&provider](const trust::Vec3& point) -> std::optional<trust::Vec3>
        {
            const std::optional<CharacterPosition> snapped = provider.SnapToGround(ToPosition(point));
            if (!snapped.has_value() || std::abs(snapped->y - point.y) >= kStandableMaxDy)
            {
                return std::nullopt;
            }
            return trust::Vec3{ snapped->x, snapped->y, snapped->z };
        };
    }
    return terrain;
}

void MapRuntime::TickTrustFormations(const std::uint64_t nowMillis)
{
    // A leader without trusts keeps no formation.
    std::erase_if(trustFormations_, [this](const auto& entry)
                  {
                      const auto trusts = trustsByLeader_.find(entry.first);
                      return trusts == trustsByLeader_.end() || trusts->second.empty();
                  });

    for (const auto& [leaderId, trustIds] : trustsByLeader_)
    {
        if (trustIds.empty())
        {
            continue;
        }
        const MapSession* leader = sessions_.GetSession(leaderId);
        if (leader == nullptr || leader->isClientless || !leader->character.has_value() || leader->isLinkDead ||
            leader->airshipTravel.has_value() || !IsReadyPlayerVisibilitySession(*leader))
        {
            continue;
        }

        std::vector<trust::RosterTrust> roster;
        std::vector<const MapSession*>  steered;
        for (const std::uint32_t trustId : trustIds)
        {
            const MapSession* trust = sessions_.GetSession(trustId);
            if (trust == nullptr || !trust->isClientless || !trust->character.has_value())
            {
                continue;
            }
            roster.push_back({ trust->character->id, trust::RoleOfClass(static_cast<std::uint8_t>(trust->character->parameters.mainSkill)) });
            if (trust->zoneInComplete && SameArea(*trust->character, *leader->character) && !trust->IsKO())
            {
                steered.push_back(trust);
            }
        }

        trust::Formation&    formation  = trustFormations_[leaderId];
        const trust::Terrain terrain    = TrustTerrain(*leader);
        const bool           hasNavmesh = Movement().Navmeshes().ProviderForZone(leader->character->currentZoneId).HasNavmesh();
        formation.Update(
            nowMillis,
            trust::LeaderSample{ ToVec3(leader->character->position), leader->character->position.rotation },
            roster,
            hasNavmesh,
            terrain);

        // Living party members in the leader's area, for the spacing between stopped trusts.
        std::vector<trust::FormationPeer> peers;
        std::unordered_set<std::uint32_t> seen;
        const auto                        addPeer = [&](const MapSession* member)
        {
            if (member == nullptr || !member->character.has_value() || member->IsKO() ||
                !SameArea(*member->character, *leader->character) || !seen.insert(member->character->id).second)
            {
                return;
            }
            peers.push_back({ member->character->id, member->isClientless, ToVec3(member->character->position) });
        };
        addPeer(leader);
        for (const MapSession* trust : steered)
        {
            addPeer(trust);
        }
        if (leader->currentParty.has_value())
        {
            for (const std::uint32_t memberId : leader->currentParty->memberActorIds)
            {
                addPeer(sessions_.FindSessionByCharacterId(memberId));
            }
        }

        std::unordered_set<std::uint32_t> followed;
        for (const MapSession* trust : steered)
        {
            const trust::FollowTrust follow{
                trust->character->id,
                ToVec3(trust->character->position),
                trust->character->position.rotation,
                IsEngaged(*trust),
            };
            formation.Follow(nowMillis, follow, peers, terrain);
            followed.insert(follow.actorId);
        }
        for (const trust::RosterTrust& member : roster)
        {
            if (!followed.contains(member.actorId))
            {
                formation.Forget(member.actorId);
            }
        }
    }
}

void MapRuntime::FillTrustFormation(const MapSession& trust, trust::View& view, const std::uint64_t nowMillis) const
{
    if (const auto found = trustFormations_.find(trust.clientlessLeaderSessionId); found != trustFormations_.end())
    {
        const trust::Formation& formation = found->second;
        view.formationGoal                = formation.GoalOf(trust.character->id);
        view.leaderMoving                 = formation.LeaderMoving(nowMillis);
    }

    // The melee angles other trusts have reserved, including the ones they are still walking to.
    for (trust::MemberView& member : view.party)
    {
        if (!member.isTrust || member.actorId == trust.character->id)
        {
            continue;
        }
        const MapSession* other = sessions_.FindSessionByCharacterId(member.actorId);
        if (other == nullptr)
        {
            continue;
        }
        const auto brain = trustBrains_.find(other->sessionId);
        if (brain != trustBrains_.end() && brain->second.hasMeleeSlot && brain->second.engagedTargetId == brain->second.meleeTargetId)
        {
            member.hasMeleeSlot  = true;
            member.meleeTargetId = brain->second.meleeTargetId;
            member.meleeAngle    = brain->second.meleeAngle;
        }
    }
}

} // namespace bahamut::map
