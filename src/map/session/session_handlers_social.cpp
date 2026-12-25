#include "map_session_container.h"
#include "session_lifecycle.h"

#include "actor/achievement_data.h"
#include "gm_command_parser.h"
#include "player_title_selection.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x0134_set_player_title.h"
#include "protocol/game/c2s/0x0135_achievement_rate_request.h"
#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"
#include "protocol/game/c2s/0x01c5_recruiter_state_request.h"
#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"
#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"
#include "protocol/game/c2s/0x01c8_recruitment_details_request.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/c2s/0x01ca_remove_blacklist.h"
#include "protocol/game/c2s/0x01cb_blacklist_request.h"
#include "protocol/game/c2s/0x01cc_add_friendlist.h"
#include "protocol/game/c2s/0x01cd_remove_friendlist.h"
#include "protocol/game/c2s/0x01ce_friendlist_request.h"
#include "protocol/game/c2s/0x01cf_friend_status_request.h"
#include "protocol/game/s2c/0x019d_set_player_title.h"
#include "protocol/game/s2c/0x019f_achievement_achieved_count.h"
#include "protocol/game/s2c/0x01c9_blacklist_added.h"
#include "protocol/game/s2c/0x01ca_blacklist_removed.h"
#include "protocol/game/s2c/0x01cb_send_blacklist.h"
#include "protocol/game/s2c/0x01cc_friendlist_added.h"
#include "protocol/game/s2c/0x01cd_friendlist_removed.h"
#include "protocol/game/s2c/0x01ce_send_friendlist.h"
#include "protocol/game/s2c/0x01cf_friend_status.h"
#include "session/session_handler_common.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

using session_detail::ensureSocialLoaded;
using session_detail::equalsIgnoreAsciiCase;
using session_detail::makeInvalidPacketPlan;

bool IsRecruitmentContentRestricted(const MapSessionContainer& sessions, std::uint32_t sessionId)
{
    const MapSession* session = sessions.GetSession(sessionId);
    if (session == nullptr || !session->character)
    {
        return false;
    }
    const auto& character = *session->character;
    for (const auto& director : session->directors)
    {
        if (director.isOwned && director.isStarted && director.zoneId == character.currentZoneId &&
            director.guildleve && director.guildleve->phase == MapDirectorState::Guildleve::Phase::Started)
        {
            return true;
        }
    }

    if (session->contentParticipation)
    {
        const auto& link  = *session->contentParticipation;
        const auto* owner = sessions.GetSession(link.ownerSessionId);
        if (owner != nullptr && owner->registrationGeneration == link.ownerRegistrationGeneration)
        {
            for (const auto& area : owner->contentAreas)
            {
                if (area.contentAreaId == link.contentAreaId &&
                    area.registrationGeneration == link.areaRegistrationGeneration &&
                    area.directorActorId == link.directorActorId)
                {
                    return area.guildleveId != 0 || area.maxPartySize <= 1;
                }
            }
        }
        // Admission remains locked while its owner or area is being torn down.
        return true;
    }

    for (const auto& area : session->contentAreas)
    {
        if (area.ownerSessionId == sessionId && area.parentZoneId == character.currentZoneId &&
            character.currentPrivateArea == area.areaName && character.currentPrivateAreaType == area.privateAreaType &&
            character.currentContentInstanceId == ContentInstanceIdOf(area))
        {
            return area.guildleveId != 0 || area.maxPartySize <= 1;
        }
    }

    // Past scenes are solo; unknown live content stays locked until exit.
    return character.currentPrivateArea == "PrivateAreaMasterPast" || character.currentContentInstanceId != 0 ||
           (character.currentPrivateArea && IsContentPrivateAreaName(*character.currentPrivateArea));
}

namespace
{

[[nodiscard]] MapSessionPlan makeRecruitmentWorldQuery(
    const protocol::SubPacket& packet, const MapSession* session, MapSessionAction action, bool contentRestricted = false)
{
    MapSessionPlan plan;
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    if (!session->character.has_value())
    {
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }
    auto stream = protocol::SerializeSubPacket(packet);
    if (!stream.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }
    plan.action = action;
    plan.scope  = session->ipcScope;
    plan.zoneId = session->zoneId;
    AppendMapBackendSend(plan, session->ipcScope, bahamut::ipc::ClientPacketRelay{ packet.header.sourceId, std::move(*stream), contentRestricted });
    return plan;
}

[[nodiscard]] std::vector<social::Entry> savedFriends(const MapSession& session)
{
    std::vector<social::Entry> entries;
    for (const MapFriendlistEntry& row : session.friendlistEntries)
    {
        entries.push_back({ row.id, row.slot, row.name, row.targetCharacterId });
    }
    return entries;
}

void queueFriendPresence(MapSessionPlan& plan, MapSession& session, std::optional<MapFriendlistEntry> added = {}, std::size_t offset = 0)
{
    MapFriendPresenceRequest pending;
    pending.scope     = session.ipcScope;
    plan.scope        = pending.scope;
    pending.requestId = session.nextFriendPresenceRequestId++;
    pending.entries   = session.friendlistEntries;
    pending.added     = std::move(added);
    pending.offset    = offset;
    bahamut::ipc::SocialPresenceRequest request;
    request.sessionId         = session.sessionId;
    request.sessionGeneration = session.registrationGeneration;
    request.requestId         = pending.requestId;
    for (const MapFriendlistEntry& entry : pending.entries)
    {
        request.targetCharacterIds.push_back(entry.targetCharacterId.value_or(0));
    }
    session.pendingFriendPresence.insert_or_assign(pending.requestId, std::move(pending));
    AppendMapBackendSend(plan, session.ipcScope, std::move(request));
}

[[nodiscard]] std::vector<protocol::map::FriendlistEntry> makeProtocolFriendlistEntries(
    const std::vector<MapFriendlistEntry>& entries)
{
    std::vector<protocol::map::FriendlistEntry> packetEntries;
    packetEntries.reserve(entries.size());
    for (const MapFriendlistEntry& entry : entries)
    {
        packetEntries.push_back(protocol::map::FriendlistEntry{ entry.id, entry.name });
    }

    return packetEntries;
}

} // namespace

MapSessionPlan MapSessionContainer::ApplyChat(const protocol::SubPacket& subPacket)
{
    protocol::map::ChatMessagePacketParseResult parsed =
        protocol::map::ParseChatMessagePacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    const bool isCommand = parsed.packet->message.starts_with(kGmCommandPrefix);
    const bool isBroadcast =
        parsed.packet->logType == protocol::map::kMessageTypeSay || parsed.packet->logType == protocol::map::kMessageTypeShout ||
        parsed.packet->logType == protocol::map::kMessageTypeCustomEmote;

    found->second.lastChatUnknown        = parsed.packet->unknown;
    found->second.lastChatX              = parsed.packet->x;
    found->second.lastChatY              = parsed.packet->y;
    found->second.lastChatZ              = parsed.packet->z;
    found->second.lastChatRotation       = parsed.packet->rotation;
    found->second.lastChatLogType        = parsed.packet->logType;
    found->second.lastChatMessage        = std::move(parsed.packet->message);
    found->second.lastChatWasCommand     = isCommand;
    found->second.lastChatNeedsBroadcast = isBroadcast;
    ++found->second.chatCount;

    if (isCommand)
    {
        // Queue every command line. Dispatch filters unknown commands.
        found->second.pendingGmCommands.push_back(found->second.lastChatMessage);
    }

    MapSessionPlan plan;
    plan.action = MapSessionAction::ChatReceived;
    plan.zoneId = found->second.zoneId;

    return plan;
}

MapSessionPlan ApplySetPlayerTitleRequest(MapSessionContainer& sessions, const protocol::SubPacket& subPacket)
{
    const auto parsed = protocol::map::ParseSetPlayerTitleRequestPacket(subPacket);
    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    MapSessionPlan plan;
    MapSession*    session = sessions.GetSession(subPacket.header.sourceId);
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    if (!session->character)
    {
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    plan.zoneId         = session->zoneId;
    const auto selected = SelectPlayerTitle(*session, parsed.packet->titleId);
    if (selected.status == PlayerTitleSelectionStatus::Applied)
    {
        plan.action = MapSessionAction::PlayerTitleRequested;
    }
    else if (selected.status == PlayerTitleSelectionStatus::Refused && selected.currentTitle)
    {
        auto correction = protocol::map::BuildSetPlayerTitlePacket(session->character->id, *selected.currentTitle);
        if (!correction)
        {
            plan.error = MapSessionError::PacketBuildFailed;
            return plan;
        }
        plan.clientSends.push_back(std::move(*correction));
    }
    return plan;
}

std::vector<protocol::SubPacket> RecoverHeldPlayerTitleSelection(MapSession& session)
{
    if (!session.character || !session.playerTitleSelectionHeld)
    {
        return {};
    }
    const auto recovered = RecoverPlayerTitleSelection(session);
    if (recovered.status != PlayerTitleSelectionStatus::Applied || !recovered.currentTitle)
    {
        return {};
    }
    auto correction = protocol::map::BuildSetPlayerTitlePacket(session.character->id, *recovered.currentTitle);
    if (!correction)
    {
        return {};
    }
    return { std::move(*correction) };
}

MapSessionPlan MapSessionContainer::ApplyAchievementRateRequest(
    const protocol::SubPacket& subPacket)
{
    protocol::map::AchievementRateRequestPacketParseResult parsed =
        protocol::map::ParseAchievementRateRequestPacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    found->second.lastAchievementRateId = parsed.packet->achievementId;

    MapSessionPlan plan;
    plan.action         = MapSessionAction::AchievementRateRequested;
    plan.zoneId         = found->second.zoneId;
    const auto progress = GetAchievementProgress(found->second.character->id, parsed.packet->achievementId);
    if (!progress.Succeeded())
    {
        plan.error = MapSessionError::AchievementProgressLoadFailed;
        return plan;
    }
    const auto stepMask = GetAchievementStepMask(found->second.character->id, parsed.packet->achievementId);
    if (!stepMask)
    {
        plan.error = MapSessionError::AchievementProgressLoadFailed;
        return plan;
    }
    // xivl-client-structs:docs/achievement-rate-consumer.md: one routed update fills the cache.
    auto reply = protocol::map::BuildAchievementAchievedCountPacket(
        found->second.character->id, progress.progress->achievementId, progress.progress->progress, progress.progress->progressFlags | *stepMask);
    if (!reply)
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }
    plan.clientSends.push_back(std::move(*reply));
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyStartRecruitingRequest(const protocol::SubPacket& subPacket)
{
    if (!protocol::map::ParseStartRecruitingRequestPacket(subPacket).Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    return makeRecruitmentWorldQuery(subPacket, GetSession(subPacket.header.sourceId), MapSessionAction::StartRecruitingRequested, IsRecruitmentContentRestricted(*this, subPacket.header.sourceId));
}

MapSessionPlan MapSessionContainer::ApplyEndRecruitingRequest(const protocol::SubPacket& subPacket)
{
    if (!protocol::map::ParseEndRecruitingRequestPacket(subPacket).Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    return makeRecruitmentWorldQuery(subPacket, GetSession(subPacket.header.sourceId), MapSessionAction::EndRecruitingRequested);
}

MapSessionPlan MapSessionContainer::ApplyRecruiterStateRequest(const protocol::SubPacket& subPacket)
{
    if (!protocol::map::ParseRecruiterStateRequestPacket(subPacket).Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    return makeRecruitmentWorldQuery(subPacket, GetSession(subPacket.header.sourceId), MapSessionAction::RecruiterStateRequested);
}

MapSessionPlan MapSessionContainer::ApplyRecruitingAccepted(const protocol::SubPacket& subPacket)
{
    if (!protocol::map::ParseRecruitingAcceptedPacket(subPacket).Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    return makeRecruitmentWorldQuery(subPacket, GetSession(subPacket.header.sourceId), MapSessionAction::RecruitingAcceptedReceived, IsRecruitmentContentRestricted(*this, subPacket.header.sourceId));
}

MapSessionPlan MapSessionContainer::ApplyRecruitmentSearchRequest(const protocol::SubPacket& subPacket)
{
    if (!protocol::map::ParseRecruitmentSearchRequestPacket(subPacket).Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    return makeRecruitmentWorldQuery(subPacket, GetSession(subPacket.header.sourceId), MapSessionAction::RecruitmentSearchRequested);
}

MapSessionPlan MapSessionContainer::ApplyRecruitmentDetailsRequest(const protocol::SubPacket& subPacket)
{
    if (!protocol::map::ParseRecruitmentDetailsRequestPacket(subPacket).Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    return makeRecruitmentWorldQuery(subPacket, GetSession(subPacket.header.sourceId), MapSessionAction::RecruitmentDetailsRequested);
}

MapSessionPlan MapSessionContainer::ApplyAddBlacklist(const protocol::SubPacket& subPacket)
{
    const auto parsed = protocol::map::ParseAddBlacklistPacket(subPacket);
    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    const std::uint32_t sessionId = subPacket.header.sourceId;
    MapSession*         session   = GetSession(sessionId);
    MapSessionPlan      plan;
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    if (!session->character.has_value())
    {
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }
    plan.action                            = MapSessionAction::AddBlacklistRequested;
    plan.zoneId                            = session->zoneId;
    session->lastBlacklistName             = parsed.packet->name;
    const bool                   loaded    = ensureSocialLoaded(*session, false);
    bool                         succeeded = false;
    std::optional<social::Entry> saved;
    if (loaded)
    {
        const auto target = social::ResolveTarget(session->character->id, parsed.packet->name);
        if (target.has_value())
        {
            saved = social::Add(session->character->id, false, *target, session->blacklistEntries);
        }
        succeeded = saved.has_value();
    }
    if (succeeded)
    {
        if (std::none_of(session->blacklistEntries.begin(), session->blacklistEntries.end(), [&](const social::Entry& row)
                         {
                             return row.slot == saved->slot;
                         }))
        {
            session->blacklistEntries.push_back(*saved);
            session->blacklistNames.push_back(saved->name);
        }
        else if (saved->name != parsed.packet->name)
        {
            // The client appends a successful name unconditionally and compares bytes, so
            // confirming a listed name typed in another case would duplicate the row.
            succeeded = false;
        }
    }
    const auto response = protocol::map::BuildBlacklistAddedPacket(sessionId, succeeded, succeeded ? saved->name : parsed.packet->name);
    if (!response.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }
    plan.clientSends.push_back(*response);
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyRemoveBlacklist(const protocol::SubPacket& subPacket)
{
    const auto parsed = protocol::map::ParseRemoveBlacklistPacket(subPacket);
    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    const std::uint32_t sessionId = subPacket.header.sourceId;
    MapSession*         session   = GetSession(sessionId);
    MapSessionPlan      plan;
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    if (!session->character.has_value())
    {
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }
    plan.action                = MapSessionAction::RemoveBlacklistRequested;
    plan.zoneId                = session->zoneId;
    session->lastBlacklistName = parsed.packet->name;
    const bool loaded          = ensureSocialLoaded(*session, false);
    bool       succeeded       = false;
    // The client erases only the row whose name equals the reply byte for byte.
    std::string removedName = parsed.packet->name;
    if (loaded)
    {
        auto row  = std::find_if(session->blacklistEntries.begin(), session->blacklistEntries.end(), [&](const auto& entry)
                                 {
                                    return equalsIgnoreAsciiCase(entry.name, parsed.packet->name);
                                 });
        succeeded = row != session->blacklistEntries.end() && social::Remove(session->character->id, false, row->slot);
        if (succeeded)
        {
            removedName = row->name;
            session->blacklistEntries.erase(row);
        }
    }
    if (succeeded)
    {
        session->blacklistNames.clear();
        for (const social::Entry& row : session->blacklistEntries)
        {
            session->blacklistNames.push_back(row.name);
        }
    }
    const auto response = protocol::map::BuildBlacklistRemovedPacket(sessionId, succeeded, removedName);
    if (!response.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }
    plan.clientSends.push_back(*response);
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyBlacklistRequest(const protocol::SubPacket& subPacket)
{
    const auto parsed = protocol::map::ParseBlacklistRequestPacket(subPacket);
    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    const std::uint32_t sessionId = subPacket.header.sourceId;
    MapSession*         session   = GetSession(sessionId);
    MapSessionPlan      plan;
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    if (!session->character.has_value())
    {
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }
    plan.action = MapSessionAction::BlacklistRequested;
    plan.zoneId = session->zoneId;
    if (!ensureSocialLoaded(*session, false))
    {
        plan.error = MapSessionError::CharacterLoadFailed;
        return plan;
    }
    const std::size_t offset   = parsed.packet->offset;
    const auto        response = protocol::map::BuildSendBlacklistPacket(sessionId,
                                                                         session->blacklistNames,
                                                                         offset);
    if (!response.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }
    session->lastBlacklistResponseCount = std::min(
        offset < session->blacklistNames.size() ? session->blacklistNames.size() - offset : std::size_t{ 0 },
        protocol::map::kSendBlacklistMaxNames);
    plan.clientSends.push_back(*response);
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyAddFriendlist(const protocol::SubPacket& subPacket)
{
    const auto parsed = protocol::map::ParseAddFriendlistPacket(subPacket);
    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    const std::uint32_t sessionId = subPacket.header.sourceId;
    MapSession*         session   = GetSession(sessionId);
    MapSessionPlan      plan;
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    if (!session->character.has_value())
    {
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }
    plan.action                            = MapSessionAction::AddFriendlistRequested;
    plan.zoneId                            = session->zoneId;
    session->lastFriendlistName            = parsed.packet->name;
    const bool                   loaded    = ensureSocialLoaded(*session, true);
    bool                         succeeded = false;
    std::optional<social::Entry> saved;
    if (loaded)
    {
        const auto target = social::ResolveTarget(session->character->id, parsed.packet->name);
        if (target.has_value())
        {
            saved = social::Add(session->character->id, true, *target, savedFriends(*session));
        }
        succeeded = saved.has_value();
    }
    if (succeeded)
    {
        auto row = std::find_if(session->friendlistEntries.begin(), session->friendlistEntries.end(), [&](const MapFriendlistEntry& entry)
                                {
                                    return entry.id == saved->id;
                                });
        if (row == session->friendlistEntries.end())
        {
            session->friendlistEntries.push_back({ saved->id, saved->name, saved->slot, saved->targetCharacterId });
        }
        session->lastFriendlistName = saved->name;
        queueFriendPresence(plan, *session, MapFriendlistEntry{ saved->id, saved->name, saved->slot, saved->targetCharacterId });
        return plan;
    }
    const auto response = protocol::map::BuildFriendlistAddedPacket(sessionId, false, 0, false, parsed.packet->name);
    if (!response.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }
    plan.clientSends.push_back(*response);
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyRemoveFriendlist(const protocol::SubPacket& subPacket)
{
    const auto parsed = protocol::map::ParseRemoveFriendlistPacket(subPacket);
    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    const std::uint32_t sessionId = subPacket.header.sourceId;
    MapSession*         session   = GetSession(sessionId);
    MapSessionPlan      plan;
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    if (!session->character.has_value())
    {
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }
    plan.action                 = MapSessionAction::RemoveFriendlistRequested;
    plan.zoneId                 = session->zoneId;
    session->lastFriendlistName = parsed.packet->name;
    const bool loaded           = ensureSocialLoaded(*session, true);
    bool       succeeded        = false;
    // The client erases only the row whose name equals the reply byte for byte.
    std::string removedName = parsed.packet->name;
    if (loaded)
    {
        auto row  = std::find_if(session->friendlistEntries.begin(), session->friendlistEntries.end(), [&](const auto& entry)
                                 {
                                    return equalsIgnoreAsciiCase(entry.name, parsed.packet->name);
                                 });
        succeeded = row != session->friendlistEntries.end() && social::Remove(session->character->id, true, row->slot);
        if (succeeded)
        {
            removedName = row->name;
            session->friendlistEntries.erase(row);
        }
    }
    const auto response = protocol::map::BuildFriendlistRemovedPacket(sessionId, succeeded, removedName);
    if (!response.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }
    plan.clientSends.push_back(*response);
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyFriendlistRequest(const protocol::SubPacket& subPacket)
{
    const auto parsed = protocol::map::ParseFriendlistRequestPacket(subPacket);
    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    const std::uint32_t sessionId = subPacket.header.sourceId;
    MapSession*         session   = GetSession(sessionId);
    MapSessionPlan      plan;
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    if (!session->character.has_value())
    {
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }
    plan.action = MapSessionAction::FriendlistRequested;
    plan.zoneId = session->zoneId;
    if (!ensureSocialLoaded(*session, true))
    {
        plan.error = MapSessionError::CharacterLoadFailed;
        return plan;
    }
    const std::size_t offset   = parsed.packet->num1;
    const auto        response = protocol::map::BuildSendFriendlistPacket(sessionId,
                                                                          makeProtocolFriendlistEntries(session->friendlistEntries),
                                                                          offset);
    if (!response.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }
    session->lastFriendlistResponseCount = std::min(
        offset < session->friendlistEntries.size() ? session->friendlistEntries.size() - offset : std::size_t{ 0 },
        protocol::map::kSendFriendlistMaxNames);
    plan.clientSends.push_back(*response);
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyFriendStatusRequest(const protocol::SubPacket& subPacket)
{
    const auto parsed = protocol::map::ParseFriendStatusRequestPacket(subPacket);
    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }
    const std::uint32_t sessionId = subPacket.header.sourceId;
    MapSession*         session   = GetSession(sessionId);
    MapSessionPlan      plan;
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    if (!session->character.has_value())
    {
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }
    plan.action = MapSessionAction::FriendStatusRequested;
    plan.zoneId = session->zoneId;
    if (!ensureSocialLoaded(*session, true))
    {
        plan.error = MapSessionError::CharacterLoadFailed;
        return plan;
    }
    queueFriendPresence(plan, *session, {}, parsed.packet->offset);
    return plan;
}

MapSessionPlan MapSessionContainer::ApplySocialPresenceResult(const bahamut::ipc::SocialPresenceResult& message)
{
    if (message.playerSearch)
    {
        return ApplyPlayerSearchResult(message);
    }
    MapSession*    session = GetSession(message.sessionId);
    MapSessionPlan plan;
    if (session == nullptr)
    {
        plan.error = MapSessionError::MissingSession;
        return plan;
    }
    plan.action      = MapSessionAction::FriendStatusRequested;
    plan.zoneId      = session->zoneId;
    const auto found = session->pendingFriendPresence.find(message.requestId);
    if (session->registrationGeneration != message.sessionGeneration ||
        found == session->pendingFriendPresence.end() ||
        found->second.entries.size() != message.online.size())
    {
        return plan;
    }
    const auto pending = std::move(found->second);
    plan.scope         = pending.scope;
    session->pendingFriendPresence.erase(found);
    const auto isCurrent = [&](const MapFriendlistEntry& row)
    {
        return std::any_of(session->friendlistEntries.begin(), session->friendlistEntries.end(), [&](const MapFriendlistEntry& current)
                           {
                               return row.id == current.id && row.targetCharacterId == current.targetCharacterId;
                           });
    };
    std::vector<protocol::map::FriendStatusEntry> statuses;
    bool                                          addedOnline = false;
    for (std::size_t i = 0; i < pending.entries.size(); ++i)
    {
        const MapFriendlistEntry& row = pending.entries[i];
        if (!isCurrent(row))
        {
            continue;
        }
        statuses.push_back({ row.id, message.online[i] != 0 });
        if (pending.added.has_value() && pending.added->id == row.id &&
            pending.added->targetCharacterId == row.targetCharacterId)
        {
            addedOnline = message.online[i] != 0;
        }
    }
    if (pending.added.has_value() && isCurrent(*pending.added))
    {
        auto added = protocol::map::BuildFriendlistAddedPacket(message.sessionId, true, pending.added->id, addedOnline, pending.added->name);
        if (!added.has_value())
        {
            plan.error = MapSessionError::PacketBuildFailed;
            return plan;
        }
        plan.clientSends.push_back(std::move(*added));
    }
    if (statuses.empty() && !pending.entries.empty())
    {
        return plan;
    }
    const std::size_t first = std::min(pending.offset, statuses.size());
    const std::size_t count = std::min(statuses.size() - first, protocol::map::kFriendStatusMaxEntries);
    // The status sent with a friend add is unsolicited, so it must not start a paging chain.
    const std::size_t next   = !pending.added.has_value() && first + count < statuses.size() ? first + count : 0;
    auto              status = protocol::map::BuildFriendStatusPacket(
        message.sessionId, std::span(statuses).subspan(first, count), static_cast<std::uint32_t>(next));
    if (!status.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }
    plan.clientSends.push_back(std::move(*status));
    session->lastFriendStatusResponseCount = count;
    return plan;
}

} // namespace bahamut::map
