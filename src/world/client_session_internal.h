#pragma once

// Helpers shared by the client_session*.cpp files. Not part of the public
// interface; include only from those files.

#include "client_session.h"

#include "group/world_group_cache.h"
#include "hash/murmur2.h"
#include "protocol/game/s2c/0x012f_kick_event.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/support/lua_params.h"
#include "route/character_zone.h"
#include "settings.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace bahamut::world
{

// Poll retained map ownership at most once per second per character.
inline constexpr std::chrono::seconds kRetiringMapEndRetryInterval{ 1 };

using protocol::game::support::AppendLuaActor;
using protocol::game::support::AppendLuaEnd;
using protocol::game::support::AppendLuaInt32;
using protocol::game::support::AppendLuaNil;
using protocol::game::support::AppendLuaString;

inline constexpr std::uint32_t kWorldMasterActorId     = 0x5FF80001;
inline constexpr std::uint64_t kPartyGroupOwnerLowBits = 0xB36F92ULL;
inline constexpr std::uint8_t  kSystemLog              = 0x20;

inline constexpr std::uint16_t kPartyInviteUnavailableTextId = 30544;

inline constexpr std::uint16_t kPartyJoinFullTextId = 30511;

inline WorldBackendSessionPlan MakeBackendError(
    WorldBackendSessionError error,
    std::uint32_t            sessionId = 0)
{
    return { WorldBackendSessionAction::None, error, sessionId, std::nullopt };
}

inline WorldBackendSessionError ToBackendSessionError(WorldPartyError error)
{
    switch (error)
    {
        case WorldPartyError::None:
            return WorldBackendSessionError::None;
        case WorldPartyError::MissingSession:
            return WorldBackendSessionError::MissingSession;
        case WorldPartyError::InvalidGroupType:
            return WorldBackendSessionError::UnsupportedPacket;
        case WorldPartyError::MissingParty:
        case WorldPartyError::MissingPendingInvite:
        case WorldPartyError::NotLeader:
        case WorldPartyError::NotMember:
        case WorldPartyError::InvalidOperation:
        case WorldPartyError::PendingInvite:
        case WorldPartyError::PartyFull:
        case WorldPartyError::InviteExpired:
            return WorldBackendSessionError::InvalidPacket;
    }

    return WorldBackendSessionError::InvalidPacket;
}

inline WorldBackendSessionError ToBackendSessionError(WorldLinkshellError error)
{
    switch (error)
    {
        case WorldLinkshellError::None:
            return WorldBackendSessionError::None;
        case WorldLinkshellError::Unsupported:
            return WorldBackendSessionError::UnsupportedPacket;
        case WorldLinkshellError::RepositoryFailure:
            return WorldBackendSessionError::RepositoryFailure;
        case WorldLinkshellError::NotFound:
        case WorldLinkshellError::InvalidOperation:
        case WorldLinkshellError::NotMember:
        case WorldLinkshellError::FullLinkshell:
        case WorldLinkshellError::MaxMemberships:
            return WorldBackendSessionError::InvalidPacket;
    }

    return WorldBackendSessionError::InvalidPacket;
}

inline WorldBackendSessionError ToBackendSessionError(WorldGroupRelationError error)
{
    switch (error)
    {
        case WorldGroupRelationError::None:
            return WorldBackendSessionError::None;
        case WorldGroupRelationError::MissingRelation:
        case WorldGroupRelationError::SelfRelation:
        case WorldGroupRelationError::DuplicateRelation:
            return WorldBackendSessionError::InvalidPacket;
    }

    return WorldBackendSessionError::InvalidPacket;
}

[[nodiscard]] inline std::optional<protocol::SubPacket> BuildWorldGameMessage(
    std::uint16_t                 textId,
    std::span<const std::uint8_t> encodedLuaParams = {})
{
    return protocol::map::BuildGameMessageWithoutActorPacket(
        kWorldMasterActorId,
        kWorldMasterActorId,
        textId,
        kSystemLog,
        encodedLuaParams);
}

[[nodiscard]] inline std::optional<protocol::SubPacket> BuildWorldGameMessageWithParams(
    std::uint16_t                    textId,
    const std::vector<std::uint8_t>& encodedLuaParams)
{
    return BuildWorldGameMessage(
        textId,
        std::span<const std::uint8_t>(encodedLuaParams.data(), encodedLuaParams.size()));
}

[[nodiscard]] inline protocol::map::GroupWorkValue MakePartyOwnerWorkValue(
    std::uint32_t leaderActorId)
{
    return protocol::map::MakeGroupWorkUInt64(
        hash::MurmurHash2("partyGroupWork._globalTemp.owner"),
        (static_cast<std::uint64_t>(leaderActorId) << 32) | kPartyGroupOwnerLowBits);
}

[[nodiscard]] inline std::vector<std::uint8_t> MakeActorParams(std::uint32_t actorId)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaActor(bytes, actorId);
    AppendLuaEnd(bytes);
    return bytes;
}

[[nodiscard]] inline bool ContainsLinkshellMember(
    const WorldLinkshellSnapshot& linkshell,
    std::uint32_t                 actorId)
{
    return std::find_if(
               linkshell.members.begin(),
               linkshell.members.end(),
               [actorId](const WorldLinkshellMember& member)
               {
                   return member.characterId == actorId;
               }) != linkshell.members.end();
}

inline void RetainPlayerLinkshellEntryToken(
    WorldSession&  session,
    std::uint64_t  groupId,
    std::uint32_t  entryToken,
    std::uint64_t& nextMembershipGeneration)
{
    if (!session.playerLinkshellEntryTokens.contains(groupId))
    {
        session.playerLinkshellMembershipGenerations[groupId] =
            nextMembershipGeneration++;
        session.playerLinkshellSlots.push_back(groupId);
    }
    session.playerLinkshellEntryTokens[groupId] = entryToken;
}

// The client anchors its server clock on every accepted header's Unix seconds. A nonzero value
// is a literal such as the chat selector and stays.
inline void StampGameMessageTimestamp(protocol::SubPacket& packet)
{
    if (packet.gameMessage.has_value() && packet.gameMessage->timestamp == 0)
    {
        packet.gameMessage->timestamp = static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    }
}

[[nodiscard]] inline WorldBackendSessionError AppendClientPacket(
    const WorldClientSessionRegistry&  registry,
    WorldBackendSessionPlan&           plan,
    std::uint32_t                      targetSessionId,
    std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        return WorldBackendSessionError::InvalidPacket;
    }

    plan.clientPacketSends.push_back(registry.MakeClientPacketSend(targetSessionId, std::move(*packet)));
    return WorldBackendSessionError::None;
}

[[nodiscard]] inline WorldBackendSessionError AppendClientPacket(
    const WorldClientSessionRegistry&               registry,
    WorldBackendSessionPlan&                        plan,
    std::uint32_t                                   targetSessionId,
    std::optional<std::vector<protocol::SubPacket>> packets)
{
    if (!packets.has_value())
    {
        return WorldBackendSessionError::InvalidPacket;
    }

    for (protocol::SubPacket& packet : *packets)
    {
        plan.clientPacketSends.push_back(registry.MakeClientPacketSend(targetSessionId, std::move(packet)));
    }
    return WorldBackendSessionError::None;
}

// Group rows and rank work share the member order.
// xivl-client-structs:docs/linkshell-rank-work-contract.md
[[nodiscard]] inline WorldBackendSessionError AppendLinkshellRosterRefresh(
    const WorldClientSessionRegistry&         registry,
    WorldBackendSessionPlan&                  plan,
    WorldLinkshellManager&                    manager,
    WorldSession&                             session,
    std::uint64_t                             groupId,
    const std::function<bool(std::uint32_t)>& isOnline,
    std::uint64_t&                            nextMembershipGeneration)
{
    const auto cache = manager.BuildLinkshellCache(
        session.sessionId, session.currentZoneId, groupId, isOnline);
    if (!cache.has_value())
    {
        return WorldBackendSessionError::InvalidPacket;
    }

    auto roster = BuildWorldGroupRosterPackets(cache->roster);
    auto work   = protocol::map::BuildSynchGroupWorkValuesPackets(
        session.sessionId, groupId, "/_init", cache->initWorkValues);
    if (!roster.has_value() || !work.has_value())
    {
        return WorldBackendSessionError::InvalidPacket;
    }
    const auto token = protocol::map::ReadGroupHeaderSelectedEntryToken(roster->front());
    if (!token.has_value() || *token == 0)
    {
        return WorldBackendSessionError::InvalidPacket;
    }

    RetainPlayerLinkshellEntryToken(session, groupId, *token, nextMembershipGeneration);
    for (auto& packet : *roster)
    {
        plan.clientPacketSends.push_back(registry.MakeClientPacketSend(session.sessionId, std::move(packet)));
    }
    return AppendClientPacket(registry, plan, session.sessionId, std::move(work));
}

} // namespace bahamut::world
