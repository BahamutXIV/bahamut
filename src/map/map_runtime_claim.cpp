#include "map_runtime.h"

#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "protocol/game/s2c/0x000c_set_music.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/0x017d_group_members_begin.h"
#include "protocol/game/s2c/0x017e_group_members_end.h"
#include "protocol/game/s2c/0x0187_set_occupancy_group.h"
#include "protocol/game/s2c/content_members.h"
#include "protocol/game/support/group_wire.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

namespace support = protocol::game::support;

// npcWork.hateType values the client reads (captures: engage order, kill).
inline constexpr std::uint8_t kHateTypeUnengaged = 1U;
inline constexpr std::uint8_t kHateTypeEngaged   = 2U;
inline constexpr std::uint8_t kHateTypeClaimed   = 3U;
inline constexpr std::uint8_t kHateTypeDead      = 4U;

inline constexpr std::string_view kMonsterGroupInitTarget = "/_init";
inline constexpr std::string_view kMonsterGroupOwnerProperty =
    "partyGroupWork._globalTemp.owner";

[[nodiscard]] bool isSessionAliveIn(const MapSession& session, const std::uint32_t zoneId)
{
    return session.character.has_value() && session.zoneId == zoneId &&
           session.playerState == PlayerLifeState::Normal && session.Hp() > 0U;
}

// The party group id the holder's client knows, matching the party projection.
[[nodiscard]] std::uint64_t claimOccupyingGroupIdOf(const MapSession& session)
{
    if (session.currentParty.has_value() && session.currentParty->groupId != 0U)
    {
        for (const std::uint32_t memberActorId : session.currentParty->memberActorIds)
        {
            if (memberActorId != session.sessionId)
            {
                return session.currentParty->groupId;
            }
        }
    }
    return protocol::game::support::kPlayerWorkGroupFlag | static_cast<std::uint64_t>(session.sessionId);
}

[[nodiscard]] std::vector<std::uint32_t> claimMembersOf(const MapSession& session)
{
    if (session.currentParty.has_value() && !session.currentParty->memberActorIds.empty())
    {
        return session.currentParty->memberActorIds;
    }
    return { session.character->id };
}

[[nodiscard]] bool hasViewer(const MobClaim& claim, const MapSession& session)
{
    return std::any_of(
        claim.viewers.begin(),
        claim.viewers.end(),
        [&session](const MobClaimViewer& viewer)
        {
            return viewer.sessionId == session.sessionId &&
                   viewer.registrationGeneration == session.registrationGeneration;
        });
}

[[nodiscard]] std::optional<protocol::SubPacket> buildHateTypePacket(
    const std::uint32_t mobActorId,
    const std::uint32_t viewerSessionId,
    const std::uint8_t  hateType)
{
    const std::vector<protocol::map::SetActorPropertyValue> values = {
        protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2("npcWork.hateType"), hateType)
    };
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(mobActorId, "npcWork/hate", values);
    if (packet.has_value())
    {
        packet->header.targetId = viewerSessionId;
    }
    return packet;
}

// Retail returns to the field track 1-2 s after the last claimed mob dies or
// the player is KO'd.
inline constexpr std::uint64_t kFieldMusicDelayMs = 1500U;

[[nodiscard]] bool isClaimedMobFighting(const MobState& state, const std::uint32_t characterId)
{
    return state.claim.has_value() &&
           (state.currentAIState == MobAIState::Aggro ||
            state.currentAIState == MobAIState::Engaged) &&
           state.enmity.EnmityForEntity(characterId).has_value();
}

// A zone change resets battle music: zone-in plays the destination's track.
void followBattleMusicZone(MapSession& session)
{
    if (session.battleMusicZoneId != session.zoneId)
    {
        session.battleMusicZoneId  = session.zoneId;
        session.battleMusicPlaying = false;
        session.fieldMusicDueMs    = 0U;
    }
}

[[nodiscard]] std::optional<protocol::SubPacket> buildSessionMusicPacket(
    const MapSession&   session,
    const std::uint16_t track,
    const std::uint16_t mode)
{
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetMusicPacket(session.sessionId, track, mode);
    if (packet.has_value())
    {
        packet->header.targetId = session.sessionId;
    }
    return packet;
}

void appendTargeted(
    std::vector<protocol::SubPacket>&    sends,
    std::optional<protocol::SubPacket>&& packet,
    const std::uint32_t                  viewerSessionId)
{
    if (!packet.has_value())
    {
        return;
    }
    packet->header.targetId = viewerSessionId;
    sends.push_back(std::move(*packet));
}

} // namespace

bool MapRuntime::IsMobClaimable(const MobState& state) const
{
    return state.owningSessionId == 0U && state.owningContentAreaId == 0U &&
           state.isAttackable && IsMobEnemyToPlayer(state) &&
           state.currentAIState != MobAIState::Dead;
}

bool MapRuntime::TryEstablishMobClaim(MobState& state, const std::uint32_t claimantActorId)
{
    if (state.claim.has_value())
    {
        return true;
    }
    if (!IsMobClaimable(state))
    {
        return false;
    }
    const MapSession* holder = sessions_.FindSessionByCharacterId(claimantActorId);
    // A trust never holds a claim; its leader does, or nobody when the leader is gone.
    if (holder != nullptr && holder->isClientless)
    {
        holder = sessions_.GetSession(holder->clientlessLeaderSessionId);
        if (holder != nullptr && holder->isClientless)
        {
            return false;
        }
    }
    if (holder == nullptr || !holder->character.has_value() || holder->zoneId != state.zoneId)
    {
        return false;
    }

    MobClaim claim;
    claim.holderActorId    = holder->character->id;
    claim.occupyingGroupId = claimOccupyingGroupIdOf(*holder);
    claim.memberActorIds   = claimMembersOf(*holder);
    state.claim            = std::move(claim);
    return true;
}

std::vector<std::uint32_t> MapRuntime::MobClaimAudience(const MobState& state)
{
    std::vector<std::uint32_t> audience;
    for (const std::uint32_t sessionId : ResolveBroadcastAudience(
             state.zoneId, ActorBroadcastScope(state.actorId), 0, state.position))
    {
        const MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || !session->character.has_value())
        {
            continue;
        }
        // The monster group names the mob, so the viewer must have it spawned.
        if (std::find(
                session->streamedActorIds.begin(),
                session->streamedActorIds.end(),
                state.actorId) == session->streamedActorIds.end())
        {
            continue;
        }
        audience.push_back(sessionId);
    }
    return audience;
}

MonsterGroup* MapRuntime::FindMonsterGroup(const std::uint64_t groupId)
{
    const auto found = monsterGroups_.find(groupId);
    return found != monsterGroups_.end() ? &found->second : nullptr;
}

MonsterGroup& MapRuntime::EnsureMonsterGroup(MobState& state)
{
    if (MonsterGroup* group = FindMonsterGroup(state.monsterGroupId); group != nullptr)
    {
        return *group;
    }
    // A stale membership from an earlier life of this actor id goes first.
    ReleaseMonsterGroupMember(state.actorId, nullptr);

    MonsterGroup group;
    group.groupId = kMonsterGroupIdBase | static_cast<std::uint64_t>(kMonsterGroupNumberBase + ++monsterGroupCounter_);
    group.memberActorIds.push_back(state.actorId);
    state.monsterGroupId = group.groupId;
    return monsterGroups_.emplace(group.groupId, std::move(group)).first->second;
}

void MapRuntime::JoinMonsterGroup(MobState& helper, const MobState& leader)
{
    MonsterGroup* group = FindMonsterGroup(leader.monsterGroupId);
    if (group == nullptr || FindMonsterGroup(helper.monsterGroupId) != nullptr)
    {
        return;
    }
    ReleaseMonsterGroupMember(helper.actorId, nullptr);
    group->memberActorIds.push_back(helper.actorId);
    helper.monsterGroupId = group->groupId;
}

bool MapRuntime::SyncMonsterGroupViewer(
    MonsterGroup&                     group,
    const MapSession&                 session,
    const std::uint32_t               mobActorId,
    std::vector<protocol::SubPacket>& sends)
{
    // The header names only members the viewer has spawned, and always the
    // mob being shown.
    std::vector<std::uint32_t> visible;
    for (const std::uint32_t memberActorId : group.memberActorIds)
    {
        if (memberActorId == mobActorId ||
            std::find(
                session.streamedActorIds.begin(),
                session.streamedActorIds.end(),
                memberActorId) != session.streamedActorIds.end())
        {
            visible.push_back(memberActorId);
        }
    }
    if (visible.empty())
    {
        return false;
    }

    auto viewer = std::find_if(
        group.viewers.begin(),
        group.viewers.end(),
        [&session](const MonsterGroupViewer& candidate)
        {
            return candidate.sessionId == session.sessionId;
        });
    if (viewer != group.viewers.end() &&
        viewer->registrationGeneration != session.registrationGeneration)
    {
        group.viewers.erase(viewer);
        viewer = group.viewers.end();
    }
    if (viewer == group.viewers.end())
    {
        group.viewers.push_back({ session.sessionId, session.registrationGeneration, {}, std::nullopt });
        viewer = std::prev(group.viewers.end());
    }

    const std::uint32_t sessionId  = session.sessionId;
    const bool          headerSent = viewer->memberActorIds != visible;
    if (headerSent)
    {
        // Retail re-sends the header with the new member count when a pack grows.
        monsterGroupSequence_ =
            std::max<std::uint64_t>(monsterGroupSequence_ + 1U, CurrentMillisecondsUtc());
        const std::uint64_t sequenceId   = monsterGroupSequence_;
        const std::uint32_t locationCode = session.zoneId;

        protocol::map::GroupHeader header;
        header.groupId       = group.groupId;
        header.typeId        = support::GROUP_TYPE_MONSTER_PARTY;
        header.localizedName = -1;
        header.memberCount   = static_cast<std::uint32_t>(visible.size());

        std::vector<protocol::map::GroupMember> members(visible.size());
        for (std::size_t index = 0; index < visible.size(); ++index)
        {
            members[index].actorId = visible[index];
        }

        appendTargeted(
            sends,
            protocol::map::BuildGroupHeaderPacket(sessionId, locationCode, sequenceId, header),
            sessionId);
        appendTargeted(
            sends,
            protocol::map::BuildGroupMembersBeginPacket(
                sessionId,
                locationCode,
                sequenceId,
                group.groupId,
                static_cast<std::uint32_t>(members.size())),
            sessionId);
        appendTargeted(
            sends,
            protocol::map::BuildContentMembersX08Packet(
                sessionId, locationCode, sequenceId, std::span(members)),
            sessionId);
        appendTargeted(
            sends,
            protocol::map::BuildGroupMembersEndPacket(
                sessionId, locationCode, sequenceId, group.groupId),
            sessionId);
        viewer->memberActorIds = std::move(visible);
    }

    // A re-sent header repeats the occupancy too: whether the client keeps it
    // across a header update is unconfirmed, and losing it shows purple.
    if (viewer->occupyingGroupId != group.occupyingGroupId ||
        (headerSent && viewer->occupyingGroupId.has_value() && group.occupyingGroupId != 0U))
    {
        // A first claim clears, then sets (retail engage order). A re-engage
        // sets the group it kept.
        if (!viewer->occupyingGroupId.has_value() && group.occupyingGroupId != 0U)
        {
            appendTargeted(
                sends,
                protocol::map::BuildSetOccupancyGroupPacket(
                    sessionId,
                    group.groupId,
                    support::GROUP_TYPE_MONSTER_PARTY,
                    protocol::map::kSetOccupancyGroupUnoccupied),
                sessionId);
        }
        appendTargeted(
            sends,
            protocol::map::BuildSetOccupancyGroupPacket(
                sessionId,
                group.groupId,
                support::GROUP_TYPE_MONSTER_PARTY,
                group.occupyingGroupId),
            sessionId);
        viewer->occupyingGroupId = group.occupyingGroupId;
    }
    return true;
}

void MapRuntime::ReleaseMonsterGroupMember(
    const std::uint32_t               mobActorId,
    std::vector<protocol::SubPacket>* sends)
{
    for (auto entry = monsterGroups_.begin(); entry != monsterGroups_.end(); ++entry)
    {
        MonsterGroup& group  = entry->second;
        const auto    member = std::find(
            group.memberActorIds.begin(), group.memberActorIds.end(), mobActorId);
        if (member == group.memberActorIds.end())
        {
            continue;
        }
        group.memberActorIds.erase(member);
        if (const MobState* mob = mobs_.Get(mobActorId); mob != nullptr && mob->monsterGroupId == group.groupId)
        {
            mobs_.GetOrCreate(mobActorId).monsterGroupId = 0U;
        }
        if (!group.memberActorIds.empty())
        {
            return;
        }
        // Retail deletes the pack group right after its last member's 0x00CB.
        for (const MonsterGroupViewer& viewer : group.viewers)
        {
            const MapSession* session = sessions_.GetSession(viewer.sessionId);
            if (session == nullptr || session->registrationGeneration != viewer.registrationGeneration)
            {
                continue;
            }
            std::optional<protocol::SubPacket> packet =
                protocol::map::BuildDeleteMonsterGroupPacket(viewer.sessionId, group.groupId);
            if (!packet.has_value())
            {
                continue;
            }
            packet->header.targetId = viewer.sessionId;
            if (sends != nullptr)
            {
                sends->push_back(std::move(*packet));
            }
            else
            {
                AppendPendingSessionSends(viewer.sessionId, { std::move(*packet) });
            }
        }
        monsterGroups_.erase(entry);
        return;
    }
}

std::vector<std::uint32_t> MapRuntime::AppendMobClaimOccupancy(
    MobState&                            state,
    const std::span<const std::uint32_t> sessionIds,
    std::vector<protocol::SubPacket>&    sends)
{
    std::vector<std::uint32_t> added;
    if (!state.claim.has_value())
    {
        return added;
    }
    MobClaim&     claim    = *state.claim;
    MonsterGroup& group    = EnsureMonsterGroup(state);
    group.occupyingGroupId = claim.occupyingGroupId;

    for (const std::uint32_t sessionId : sessionIds)
    {
        const MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || !session->character.has_value() || hasViewer(claim, *session) ||
            !SyncMonsterGroupViewer(group, *session, state.actorId, sends))
        {
            continue;
        }
        claim.viewers.push_back({ session->sessionId, session->registrationGeneration });
        added.push_back(sessionId);
    }
    return added;
}

void MapRuntime::AppendMobClaimHateType(
    const MobState&                      state,
    const std::span<const std::uint32_t> sessionIds,
    const std::uint8_t                   hateType,
    std::vector<protocol::SubPacket>&    sends)
{
    for (const std::uint32_t sessionId : sessionIds)
    {
        appendTargeted(sends, buildHateTypePacket(state.actorId, sessionId, hateType), sessionId);
    }
}

void MapRuntime::ReleaseMobClaim(
    MobState&                         state,
    const std::uint8_t                hateType,
    std::vector<protocol::SubPacket>& sends)
{
    if (!state.claim.has_value())
    {
        return;
    }
    for (const MobClaimViewer& viewer : state.claim->viewers)
    {
        const MapSession* session = sessions_.GetSession(viewer.sessionId);
        if (session == nullptr || session->registrationGeneration != viewer.registrationGeneration)
        {
            continue;
        }
        appendTargeted(sends, buildHateTypePacket(state.actorId, viewer.sessionId, hateType), viewer.sessionId);
    }
    state.claim.reset();

    // A kill keeps the occupancy: clearing it, or deleting the group, before
    // the dead state applies paints the plate purple. The group goes at despawn.
    MonsterGroup* group = FindMonsterGroup(state.monsterGroupId);
    if (hateType == kHateTypeDead || group == nullptr || group->occupyingGroupId == 0U)
    {
        return;
    }
    // A reset frees the pack once no member still holds it. hateType leaves
    // 3 first so the plate never shows claimed without an occupancy.
    const bool packStillHeld = std::any_of(
        group->memberActorIds.begin(),
        group->memberActorIds.end(),
        [this](const std::uint32_t memberActorId)
        {
            const MobState* member = mobs_.Get(memberActorId);
            return member != nullptr && member->claim.has_value();
        });
    if (packStillHeld)
    {
        return;
    }
    group->occupyingGroupId = 0U;
    for (MonsterGroupViewer& viewer : group->viewers)
    {
        const MapSession* session = sessions_.GetSession(viewer.sessionId);
        if (session == nullptr || session->registrationGeneration != viewer.registrationGeneration ||
            viewer.occupyingGroupId == 0U)
        {
            continue;
        }
        appendTargeted(
            sends,
            protocol::map::BuildSetOccupancyGroupPacket(
                viewer.sessionId,
                group->groupId,
                support::GROUP_TYPE_MONSTER_PARTY,
                protocol::map::kSetOccupancyGroupUnoccupied),
            viewer.sessionId);
        viewer.occupyingGroupId = 0U;
    }
}

void MapRuntime::SyncMonsterGroupAudience(MobState& state, std::vector<protocol::SubPacket>& sends)
{
    // Retail builds a pack's group with the mob's spawn. Built at the claim, the
    // occupancy lands before the client's /_init exchange finishes and the plate
    // shows purple until it does.
    const std::vector<std::uint32_t> audience = MobClaimAudience(state);
    if (audience.empty())
    {
        return;
    }
    MonsterGroup& group = EnsureMonsterGroup(state);
    // A viewer that lost every member lost the group with them.
    std::erase_if(
        group.viewers,
        [this, &group](const MonsterGroupViewer& viewer)
        {
            const MapSession* session = sessions_.GetSession(viewer.sessionId);
            return session == nullptr ||
                   session->registrationGeneration != viewer.registrationGeneration ||
                   std::none_of(
                       group.memberActorIds.begin(),
                       group.memberActorIds.end(),
                       [session](const std::uint32_t memberActorId)
                       {
                           return std::find(
                                      session->streamedActorIds.begin(),
                                      session->streamedActorIds.end(),
                                      memberActorId) != session->streamedActorIds.end();
                       });
        });
    for (const std::uint32_t sessionId : audience)
    {
        if (const MapSession* session = sessions_.GetSession(sessionId); session != nullptr)
        {
            static_cast<void>(SyncMonsterGroupViewer(group, *session, state.actorId, sends));
        }
    }
}

void MapRuntime::ReconcileMobClaim(MobState& state, std::vector<protocol::SubPacket>& sends)
{
    if (!state.claim.has_value())
    {
        return;
    }
    MobClaim& claim = *state.claim;

    const bool fighting = state.currentAIState == MobAIState::Aggro ||
                          state.currentAIState == MobAIState::Engaged;
    if (!fighting)
    {
        ReleaseMobClaim(
            state,
            state.currentAIState == MobAIState::Dead ? kHateTypeDead : kHateTypeUnengaged,
            sends);
        return;
    }

    // The claim lasts while someone from the holder party is alive in the
    // mob's zone. The holder's current party replaces the stored roster.
    if (const MapSession* holder = sessions_.FindSessionByCharacterId(claim.holderActorId);
        holder != nullptr && holder->character.has_value())
    {
        claim.memberActorIds = claimMembersOf(*holder);
    }
    const bool anyoneAlive = std::any_of(
        claim.memberActorIds.begin(),
        claim.memberActorIds.end(),
        [this, &state](const std::uint32_t actorId)
        {
            const MapSession* member = sessions_.FindSessionByCharacterId(actorId);
            return member != nullptr && isSessionAliveIn(*member, state.zoneId);
        });
    if (!anyoneAlive)
    {
        ReleaseMobClaim(state, kHateTypeEngaged, sends);
        return;
    }

    MonsterGroup& group = EnsureMonsterGroup(state);
    // A party change gives the holder a new group id the viewers must learn.
    if (const MapSession* holder = sessions_.FindSessionByCharacterId(claim.holderActorId);
        holder != nullptr && holder->character.has_value())
    {
        claim.occupyingGroupId = claimOccupyingGroupIdOf(*holder);
    }
    group.occupyingGroupId = claim.occupyingGroupId;

    // A viewer that lost the mob lost the group with it.
    const auto streams = [](const MapSession& session, const std::uint32_t actorId)
    {
        return std::find(
                   session.streamedActorIds.begin(),
                   session.streamedActorIds.end(),
                   actorId) != session.streamedActorIds.end();
    };
    std::erase_if(
        claim.viewers,
        [this, &state, &streams](const MobClaimViewer& viewer)
        {
            const MapSession* session = sessions_.GetSession(viewer.sessionId);
            return session == nullptr ||
                   session->registrationGeneration != viewer.registrationGeneration ||
                   !streams(*session, state.actorId);
        });
    std::erase_if(
        group.viewers,
        [this, &group, &streams](const MonsterGroupViewer& viewer)
        {
            const MapSession* session = sessions_.GetSession(viewer.sessionId);
            return session == nullptr ||
                   session->registrationGeneration != viewer.registrationGeneration ||
                   std::none_of(
                       group.memberActorIds.begin(),
                       group.memberActorIds.end(),
                       [&session, &streams](const std::uint32_t memberActorId)
                       {
                           return streams(*session, memberActorId);
                       });
        });
    for (const MobClaimViewer& viewer : claim.viewers)
    {
        if (const MapSession* session = sessions_.GetSession(viewer.sessionId); session != nullptr)
        {
            static_cast<void>(SyncMonsterGroupViewer(group, *session, state.actorId, sends));
        }
    }

    const std::vector<std::uint32_t> audience = MobClaimAudience(state);
    const std::vector<std::uint32_t> added    = AppendMobClaimOccupancy(state, audience, sends);
    AppendMobClaimHateType(state, added, kHateTypeClaimed, sends);
}

std::uint32_t MapRuntime::ClaimCreditActorId(const MobState& state) const
{
    if (!state.claim.has_value())
    {
        return 0U;
    }
    const auto present = [this, &state](const std::uint32_t actorId)
    {
        const MapSession* session = sessions_.FindSessionByCharacterId(actorId);
        // Rewards never go to a trust, so the credit passes to a present player.
        return session != nullptr && session->character.has_value() && !session->isClientless &&
               session->zoneId == state.zoneId;
    };
    if (present(state.claim->holderActorId))
    {
        return state.claim->holderActorId;
    }
    for (const std::uint32_t memberActorId : state.claim->memberActorIds)
    {
        if (present(memberActorId))
        {
            return memberActorId;
        }
    }
    return 0U;
}

bool MapRuntime::AppendMonsterGroupInit(
    MapSession&                       session,
    const std::uint64_t               echoedGroupId,
    std::vector<protocol::SubPacket>& sends)
{
    const auto          found = monsterGroups_.find(echoedGroupId);
    const MonsterGroup* group = found != monsterGroups_.end() ? &found->second : nullptr;
    if (group == nullptr || group->memberActorIds.empty() ||
        std::none_of(
            group->viewers.begin(),
            group->viewers.end(),
            [&session](const MonsterGroupViewer& viewer)
            {
                return viewer.sessionId == session.sessionId &&
                       viewer.registrationGeneration == session.registrationGeneration;
            }))
    {
        return true;
    }

    // The pack's first member owns the group.
    const std::vector<protocol::map::GroupWorkValue> values = {
        protocol::map::MakeGroupWorkUInt64(
            hash::MurmurHash2(kMonsterGroupOwnerProperty),
            static_cast<std::uint64_t>(group->memberActorIds.front()) << 32U)
    };
    std::optional<protocol::SubPacket> init =
        protocol::map::BuildSynchGroupWorkValuesPacket(
            session.sessionId,
            group->groupId,
            kMonsterGroupInitTarget,
            values);
    if (!init.has_value())
    {
        return false;
    }
    sends.push_back(std::move(*init));
    return true;
}

const ZoneDefinition* MapRuntime::FieldBattleMusicZone(const MapSession& session) const
{
    // Private areas and content instances run their own music script.
    if (!session.character.has_value() || session.character->currentPrivateArea.has_value() ||
        session.character->currentContentInstanceId != 0U ||
        session.contentParticipation.has_value())
    {
        return nullptr;
    }
    // A leve plays its own track from start to end; fights inside it change nothing.
    if (std::any_of(
            session.directors.begin(),
            session.directors.end(),
            [](const MapDirectorState& director)
            {
                return director.guildleve.has_value();
            }))
    {
        return nullptr;
    }
    const ZoneDefinition* zone = zoneRegistry_.GetZone(session.zoneId);
    return zone != nullptr && zone->battleMusic != 0U ? zone : nullptr;
}

void MapRuntime::AppendBattleMusicStart(
    const MobState&                   state,
    const std::uint32_t               characterId,
    std::vector<protocol::SubPacket>& sends)
{
    MapSession* session = sessions_.FindSessionByCharacterId(characterId);
    if (session == nullptr || session->isClientless || !isSessionAliveIn(*session, state.zoneId) ||
        !isClaimedMobFighting(state, characterId))
    {
        return;
    }
    followBattleMusicZone(*session);
    session->fieldMusicDueMs   = 0U;
    const ZoneDefinition* zone = FieldBattleMusicZone(*session);
    if (zone == nullptr || session->battleMusicPlaying)
    {
        return;
    }
    std::optional<protocol::SubPacket> packet = buildSessionMusicPacket(
        *session, zone->battleMusic, protocol::map::kSetMusicEffectImmediate);
    if (!packet.has_value())
    {
        return;
    }
    // Retail sends the battle track as the first packet of the claim's tick.
    sends.insert(sends.begin(), std::move(*packet));
    session->battleMusicPlaying = true;
}

void MapRuntime::TickBattleMusic(const std::uint64_t nowMillis)
{
    // Characters a claimed mob in their own zone is fighting. A mob that leashes
    // clears its enmity and stops fighting, so it ends the battle like a kill.
    std::unordered_set<std::uint32_t> fighting;
    for (const std::uint32_t mobActorId : mobs_.MobIds())
    {
        const MobState* mob = mobs_.Get(mobActorId);
        if (mob == nullptr || !mob->claim.has_value())
        {
            continue;
        }
        for (const std::uint32_t memberActorId : mob->claim->memberActorIds)
        {
            const MapSession* member = sessions_.FindSessionByCharacterId(memberActorId);
            if (member != nullptr && member->zoneId == mob->zoneId &&
                isClaimedMobFighting(*mob, memberActorId))
            {
                fighting.insert(memberActorId);
            }
        }
    }

    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || !session->character.has_value())
        {
            continue;
        }
        followBattleMusicZone(*session);
        const ZoneDefinition* zone = FieldBattleMusicZone(*session);
        if (zone == nullptr)
        {
            // Content that takes over mid-fight sends its own track.
            session->battleMusicPlaying = false;
            session->fieldMusicDueMs    = 0U;
            continue;
        }

        const bool                         inBattle = isSessionAliveIn(*session, session->zoneId) &&
                                                      fighting.contains(session->character->id);
        std::optional<protocol::SubPacket> packet;
        if (inBattle)
        {
            // A new claim inside the delay keeps the battle track playing.
            session->fieldMusicDueMs = 0U;
            if (session->battleMusicPlaying)
            {
                continue;
            }
            // A party member's claim reaches this player on a later tick.
            packet = buildSessionMusicPacket(
                *session, zone->battleMusic, protocol::map::kSetMusicEffectImmediate);
            session->battleMusicPlaying = packet.has_value();
        }
        else
        {
            if (!session->battleMusicPlaying)
            {
                continue;
            }
            if (session->fieldMusicDueMs == 0U)
            {
                session->fieldMusicDueMs = nowMillis + kFieldMusicDelayMs;
                continue;
            }
            if (nowMillis < session->fieldMusicDueMs)
            {
                continue;
            }
            // Mode 4 releases the current track, waits, then requests the return track.
            packet = buildSessionMusicPacket(
                *session,
                CurrentContextMusic(*session, session->zoneId),
                protocol::map::kSetMusicEffectFadeIn);
            session->battleMusicPlaying = false;
            session->fieldMusicDueMs    = 0U;
        }
        if (packet.has_value())
        {
            std::vector<protocol::SubPacket> sends;
            sends.push_back(std::move(*packet));
            AppendPendingSessionSends(sessionId, std::move(sends));
        }
    }
}

} // namespace bahamut::map
