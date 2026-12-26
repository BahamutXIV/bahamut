#include "client_session.h"
#include "client_session_internal.h"

#include "group/world_group_cache.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"
#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"
#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"
#include "protocol/game/c2s/0x01c8_recruitment_details_request.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/support/lua_params.h"
#include "route/character_zone.h"
#include "settings.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::world
{
namespace
{

inline constexpr std::uint16_t kModifyLinkshellNameArg   = 0;
inline constexpr std::uint16_t kModifyLinkshellCrestArg  = 1;
inline constexpr std::uint16_t kModifyLinkshellMasterArg = 2;

inline constexpr std::uint16_t kLinkshellInviteMissingInviteeTextId = 30544;
inline constexpr std::uint16_t kLinkshellInviteAlreadyMemberTextId  = 25282;
inline constexpr std::uint16_t kLinkshellInviteFullTextId           = 25158;
inline constexpr std::uint16_t kLinkshellInvitePendingTextId        = 25196;
inline constexpr std::uint16_t kLinkshellInviteReceivedTextId       = 25150;
inline constexpr std::uint16_t kLinkshellInviteSentTextId           = 25151;
inline constexpr std::uint16_t kLinkshellInviteMaxMembershipsTextId = 25153;
inline constexpr std::uint16_t kLinkshellInviteJoinedSelfTextId     = 25157;
inline constexpr std::uint16_t kLinkshellInviteJoinedOtherTextId    = 25284;
inline constexpr std::uint16_t kLinkshellInviteDeclinedSelfTextId   = 25189;
inline constexpr std::uint16_t kLinkshellInviteDeclinedHostTextId   = 25190;
inline constexpr std::uint16_t kLinkshellInviteCancelHostTextId     = 25191;
inline constexpr std::uint16_t kLinkshellInviteCancelOtherTextId    = 25192;
// Takes (1, linkshell name).
inline constexpr std::uint16_t kLinkshellCreatedTextId = 25123;

// The invite, join and refuse texts take one name param.

[[nodiscard]] std::vector<std::uint8_t> MakeIntStringActorParams(
    std::int32_t     value,
    std::string_view text,
    std::uint32_t    actorId)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaInt32(bytes, value);
    AppendLuaString(bytes, text);
    AppendLuaActor(bytes, actorId);
    AppendLuaEnd(bytes);
    return bytes;
}

[[nodiscard]] std::vector<std::uint8_t> MakeIntNilActorParams(
    std::int32_t  value,
    std::uint32_t actorId)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaInt32(bytes, value);
    AppendLuaNil(bytes);
    AppendLuaActor(bytes, actorId);
    AppendLuaEnd(bytes);
    return bytes;
}

[[nodiscard]] std::vector<std::uint8_t> MakeStringIntParams(
    std::string_view text,
    std::int32_t     value)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaString(bytes, text);
    AppendLuaInt32(bytes, value);
    AppendLuaEnd(bytes);
    return bytes;
}

[[nodiscard]] std::vector<std::uint8_t> MakeIntActorStringParams(
    std::int32_t     value,
    std::uint32_t    actorId,
    std::string_view text)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaInt32(bytes, value);
    AppendLuaActor(bytes, actorId);
    AppendLuaString(bytes, text);
    AppendLuaEnd(bytes);
    return bytes;
}

[[nodiscard]] std::vector<std::uint8_t> MakeIntStringParams(
    std::int32_t     value,
    std::string_view text)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaInt32(bytes, value);
    AppendLuaString(bytes, text);
    AppendLuaEnd(bytes);
    return bytes;
}

[[nodiscard]] std::vector<std::uint8_t> MakeIntStringStringParams(
    std::int32_t     value,
    std::string_view first,
    std::string_view second)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaInt32(bytes, value);
    AppendLuaString(bytes, first);
    AppendLuaString(bytes, second);
    AppendLuaEnd(bytes);
    return bytes;
}

void ErasePlayerLinkshellEntryToken(
    WorldSession& session,
    std::uint64_t groupId)
{
    session.playerLinkshellEntryTokens.erase(groupId);
    session.playerLinkshellMembershipGenerations.erase(groupId);
    std::erase(session.playerLinkshellSlots, groupId);
}

[[nodiscard]] const WorldLinkshellMember* FindLinkshellMember(
    const WorldLinkshellSnapshot& linkshell,
    std::uint32_t                 actorId)
{
    const auto found = std::find_if(
        linkshell.members.begin(),
        linkshell.members.end(),
        [actorId](const WorldLinkshellMember& member)
        {
            return member.characterId == actorId;
        });
    return found == linkshell.members.end() ? nullptr : &*found;
}

[[nodiscard]] bool CanManageLinkshellMembers(
    const WorldLinkshellSnapshot& linkshell,
    std::uint32_t                 actorId)
{
    const WorldLinkshellMember* member = FindLinkshellMember(linkshell, actorId);
    return member != nullptr && member->rank >= social::kLinkshellRankLeader;
}

} // namespace

std::optional<WorldLinkshellSnapshot> WorldClientSessionRegistry::GetLinkshellByName(std::string_view name) const
{
    if (linkshellManager_ == nullptr)
    {
        return std::nullopt;
    }

    return linkshellManager_->GetLinkshellByName(name);
}

std::optional<std::uint32_t> WorldClientSessionRegistry::GetPlayerLinkshellEntryToken(
    std::uint32_t sessionId,
    std::uint64_t groupId) const
{
    const auto session = zoneSessions_.find(sessionId);
    if (session == zoneSessions_.end())
    {
        return std::nullopt;
    }

    const auto token = session->second.playerLinkshellEntryTokens.find(groupId);
    if (token == session->second.playerLinkshellEntryTokens.end())
    {
        return std::nullopt;
    }

    return token->second;
}

std::optional<std::uint32_t> WorldClientSessionRegistry::GetPlayerLinkshellSlot(
    std::uint32_t sessionId,
    std::uint64_t groupId) const
{
    const WorldSession* session = GetZoneSession(sessionId);
    if (session == nullptr)
    {
        return std::nullopt;
    }
    const auto slot = std::find(session->playerLinkshellSlots.begin(), session->playerLinkshellSlots.end(), groupId);
    if (slot == session->playerLinkshellSlots.end())
    {
        return std::nullopt;
    }
    // The client numbers its linkshells by ascending group id, whatever order it learned them in.
    return static_cast<std::uint32_t>(std::count_if(session->playerLinkshellSlots.begin(), session->playerLinkshellSlots.end(), [groupId](std::uint64_t other)
                                                    {
                                                        return other < groupId;
                                                    }));
}

std::optional<std::uint64_t> WorldClientSessionRegistry::GetPlayerLinkshellMembershipGeneration(
    std::uint32_t sessionId,
    std::uint64_t groupId) const
{
    const auto session = zoneSessions_.find(sessionId);
    if (session == zoneSessions_.end())
    {
        return std::nullopt;
    }

    const auto generation =
        session->second.playerLinkshellMembershipGenerations.find(groupId);
    if (generation == session->second.playerLinkshellMembershipGenerations.end())
    {
        return std::nullopt;
    }

    return generation->second;
}

void WorldClientSessionRegistry::SetSessionActiveLinkshellState(
    std::uint32_t    sessionId,
    std::string_view name,
    std::uint64_t    groupId)
{
    auto session = zoneSessions_.find(sessionId);
    if (session == zoneSessions_.end())
    {
        return;
    }

    session->second.activeLinkshellName    = name;
    session->second.activeLinkshellGroupId = groupId;
    session->second.activeLinkshellCrest   = 0;
    if (linkshellManager_ != nullptr && groupId != 0)
    {
        const std::optional<WorldLinkshellSnapshot> linkshell =
            linkshellManager_->GetLinkshellByGroupId(groupId);
        if (linkshell.has_value())
        {
            session->second.activeLinkshellCrest = linkshell->crestIcon;
        }
    }
}

// Remaining members get a roster so the departed row reads offline.
// xivl-client-structs:manifests/party_subsystem.json (0x017A, 0x017C-0x0182)
WorldBackendSessionError WorldClientSessionRegistry::AppendLinkshellPresenceRefresh(
    WorldBackendSessionPlan&       plan,
    std::span<const std::uint64_t> linkshellGroupIds)
{
    if (linkshellManager_ == nullptr)
    {
        return WorldBackendSessionError::None;
    }

    for (std::uint64_t groupId : linkshellGroupIds)
    {
        const std::optional<WorldLinkshellSnapshot> linkshell =
            linkshellManager_->GetLinkshellByGroupId(groupId);
        if (!linkshell.has_value())
        {
            continue;
        }

        for (const WorldLinkshellMember& member : linkshell->members)
        {
            auto memberSession = zoneSessions_.find(member.characterId);
            if (memberSession == zoneSessions_.end() ||
                !memberSession->second.playerLinkshellEntryTokens.contains(groupId))
            {
                continue;
            }

            const WorldBackendSessionError error = AppendLinkshellRosterRefresh(*this,
                                                                                plan,
                                                                                *linkshellManager_,
                                                                                memberSession->second,
                                                                                groupId,
                                                                                IsOnlinePredicate(),
                                                                                nextPlayerLinkshellMembershipGeneration_);
            if (error != WorldBackendSessionError::None)
            {
                return error;
            }
        }
    }

    return WorldBackendSessionError::None;
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendCreateLinkshell(
    const bahamut::ipc::CreateLinkshell& message)
{
    std::uint32_t sessionId = message.sessionId;
    auto          found     = zoneSessions_.find(sessionId);
    if (found == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    const auto failure = [&](WorldBackendSessionError error)
    {
        WorldBackendSessionPlan plan = MakeBackendError(error, sessionId);
        if (found->second.currentRoute.has_value())
        {
            plan.backendSends.push_back({ *found->second.currentRoute,
                                          bahamut::ipc::LinkshellResult{ sessionId, 3, message.operationId, message.sessionGeneration },
                                          found->second.attachmentScope });
        }
        return plan;
    };
    if (linkshellManager_ == nullptr)
    {
        return failure(WorldBackendSessionError::UnsupportedPacket);
    }

    const auto memberships = linkshellManager_->LoadPlayerLinkshellMemberships(sessionId);
    if (!memberships.Succeeded())
    {
        return failure(ToBackendSessionError(memberships.error));
    }
    if (memberships.linkshells.size() >= kLinkshellMaxAllowed)
    {
        return failure(WorldBackendSessionError::InvalidPacket);
    }
    WorldLinkshellCreateCheckResult check =
        linkshellManager_->CanCreateLinkshell(message.name);
    if (!check.Succeeded())
    {
        return failure(ToBackendSessionError(check.error));
    }

    std::int32_t resultCode = check.resultCode;
    if (resultCode != kLinkshellCreateResultSuccess)
    {
        return BuildLinkshellCreateResultPlan(
            sessionId,
            found->second,
            resultCode,
            message.operationId,
            message.sessionGeneration);
    }

    WorldLinkshellMutationResult created = linkshellManager_->CreateLinkshell(
        message.name,
        message.crestId,
        sessionId,
        true);
    if (!created.Succeeded() || !created.linkshell.has_value())
    {
        return failure(ToBackendSessionError(created.error));
    }

    WorldSession& session = found->second;
    if (!session.currentRoute.has_value())
    {
        return failure(WorldBackendSessionError::MissingRoute);
    }

    // The founder gets the roster, /_init and the created text, then the new
    // shell goes active before the result resumes the NPC script.

    const WorldLinkshellSnapshot&      linkshell = *created.linkshell;
    std::optional<WorldLinkshellCache> cache =
        linkshellManager_->BuildLinkshellCache(
            sessionId,
            session.currentZoneId,
            linkshell.groupId);
    if (!cache.has_value())
    {
        return failure(WorldBackendSessionError::InvalidPacket);
    }

    std::optional<std::vector<protocol::SubPacket>> roster =
        BuildWorldGroupRosterPackets(cache->roster);
    if (!roster.has_value())
    {
        return failure(WorldBackendSessionError::InvalidPacket);
    }

    const std::optional<std::uint32_t> selectedEntryToken =
        protocol::map::ReadGroupHeaderSelectedEntryToken((*roster)[0]);
    if (!selectedEntryToken.has_value() || *selectedEntryToken == 0)
    {
        return failure(WorldBackendSessionError::InvalidPacket);
    }

    const WorldLinkshellActiveResult active{ WorldLinkshellError::None,
                                             LinkshellRepositoryError::None,
                                             linkshell.groupId };

    RetainPlayerLinkshellEntryToken(
        session,
        linkshell.groupId,
        *selectedEntryToken,
        nextPlayerLinkshellMembershipGeneration_);
    session.activeLinkshellName    = linkshell.name;
    session.activeLinkshellGroupId = active.groupId;
    session.activeLinkshellCrest   = linkshell.crestIcon;

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::LinkshellCreateHandled;
    plan.sessionId = sessionId;
    for (protocol::SubPacket& packet : *roster)
    {
        plan.clientPacketSends.push_back(MakeClientPacketSend(sessionId, std::move(packet)));
    }

    WorldBackendSessionError error = AppendClientPacket(*this,
                                                        plan,
                                                        sessionId,
                                                        protocol::map::BuildSynchGroupWorkValuesPackets(
                                                            sessionId,
                                                            linkshell.groupId,
                                                            "/_init",
                                                            cache->initWorkValues));
    if (error == WorldBackendSessionError::None)
    {
        error = AppendClientPacket(*this,
                                   plan,
                                   sessionId,
                                   BuildWorldGameMessageWithParams(
                                       kLinkshellCreatedTextId,
                                       MakeIntStringParams(1, linkshell.name)));
    }
    if (error == WorldBackendSessionError::None)
    {
        error = AppendClientPacket(*this,
                                   plan,
                                   sessionId,
                                   BuildWorldActiveLinkshellCache(sessionId, active.groupId));
    }
    if (error != WorldBackendSessionError::None)
    {
        return failure(error);
    }

    plan.backendSends.push_back(
        BackendSend{ *session.currentRoute, bahamut::ipc::LinkshellPlate{ sessionId, linkshell.crestIcon }, session.attachmentScope });
    plan.backendSends.push_back(
        BackendSend{ *session.currentRoute, bahamut::ipc::LinkshellResult{ sessionId, resultCode, message.operationId, message.sessionGeneration }, session.attachmentScope });
    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendModifyLinkshell(
    const bahamut::ipc::ModifyLinkshell& message)
{
    std::uint32_t sessionId = message.sessionId;
    if (!zoneSessions_.contains(sessionId))
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    const auto resultPlan = [&](WorldBackendSessionPlan plan, std::int32_t code)
    {
        const WorldSession& session = zoneSessions_.at(sessionId);
        if (session.currentRoute.has_value())
        {
            plan.backendSends.push_back({ *session.currentRoute, bahamut::ipc::LinkshellResult{ sessionId, code, message.operationId, message.sessionGeneration }, session.attachmentScope });
        }
        return plan;
    };
    if (linkshellManager_ == nullptr)
    {
        return resultPlan(MakeBackendError(WorldBackendSessionError::UnsupportedPacket, sessionId), 3);
    }

    if (message.argCode == kModifyLinkshellNameArg || message.argCode == kModifyLinkshellMasterArg)
    {
        return resultPlan(MakeBackendError(WorldBackendSessionError::UnsupportedPacket, sessionId), 3);
    }

    if (message.argCode != kModifyLinkshellCrestArg)
    {
        return resultPlan(MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId), 3);
    }

    WorldLinkshellLoadResult loaded =
        linkshellManager_->LoadLinkshellByName(message.currentName);
    if (!loaded.Succeeded() || !loaded.linkshell.has_value() ||
        loaded.linkshell->masterCharacterId != sessionId)
    {
        return resultPlan(MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId), 3);
    }

    WorldLinkshellMutationResult changed = linkshellManager_->ChangeLinkshellCrest(
        message.currentName, message.crestId);
    if (!changed.Succeeded())
    {
        return resultPlan(MakeBackendError(ToBackendSessionError(changed.error), sessionId), 3);
    }

    WorldBackendSessionPlan plan;
    for (const WorldLinkshellMember& member : changed.linkshell->members)
    {
        if (!zoneSessions_.contains(member.characterId))
        {
            continue;
        }
        WorldBackendSessionPlan update = BuildWorldGroupWorkUpdatePlan(
            member.characterId, { changed.linkshell->groupId, "/_init" });
        if (!update.Succeeded())
        {
            return resultPlan(std::move(update), 3);
        }
        plan.clientPacketSends.insert(plan.clientPacketSends.end(),
                                      std::make_move_iterator(update.clientPacketSends.begin()),
                                      std::make_move_iterator(update.clientPacketSends.end()));
    }
    plan.action    = WorldBackendSessionAction::LinkshellCrestChanged;
    plan.sessionId = sessionId;
    for (auto& [id, session] : zoneSessions_)
    {
        if (session.activeLinkshellGroupId == changed.linkshell->groupId && session.currentRoute.has_value())
        {
            session.activeLinkshellCrest = message.crestId;
            plan.backendSends.push_back({ *session.currentRoute, bahamut::ipc::LinkshellPlate{ id, message.crestId }, session.attachmentScope });
        }
    }
    return resultPlan(std::move(plan), 0);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendDeleteLinkshell(
    const bahamut::ipc::DeleteLinkshell& message)
{
    std::uint32_t sessionId = message.sessionId;
    if (!zoneSessions_.contains(sessionId))
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    const auto resultPlan = [&](WorldBackendSessionPlan plan, std::int32_t code)
    {
        const WorldSession& session = zoneSessions_.at(sessionId);
        if (session.currentRoute.has_value())
        {
            plan.backendSends.push_back({ *session.currentRoute, bahamut::ipc::LinkshellResult{ sessionId, code, message.operationId, message.sessionGeneration }, session.attachmentScope });
        }
        return plan;
    };
    if (linkshellManager_ == nullptr)
    {
        return resultPlan(MakeBackendError(WorldBackendSessionError::UnsupportedPacket, sessionId), kLinkshellDisbandResultFailed);
    }

    WorldLinkshellLoadResult loaded = linkshellManager_->LoadLinkshellByName(message.name);
    if (loaded.error == WorldLinkshellError::NotFound ||
        (loaded.Succeeded() && loaded.linkshell->masterCharacterId != sessionId))
    {
        return resultPlan(MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId), kLinkshellDisbandResultRefused);
    }
    if (!loaded.Succeeded())
    {
        return resultPlan(MakeBackendError(ToBackendSessionError(loaded.error), sessionId), kLinkshellDisbandResultFailed);
    }

    WorldLinkshellMutationResult deleted =
        linkshellManager_->DeleteLinkshell(message.name);
    if (!deleted.Succeeded() || !deleted.linkshell.has_value())
    {
        return resultPlan(MakeBackendError(ToBackendSessionError(deleted.error), sessionId), kLinkshellDisbandResultFailed);
    }

    const std::uint64_t     groupId = deleted.linkshell->groupId;
    WorldBackendSessionPlan plan{ WorldBackendSessionAction::LinkshellDeleted, WorldBackendSessionError::None, sessionId };
    // A pending invite to the deleted shell is cancelled so neither side stays
    // locked in the relation. A packet build failure still drops the relation.
    for (const WorldGroupRelationSnapshot& relation :
         linkshellRelationManager_.GetByTopic(groupId))
    {
        WorldBackendSessionPlan cancel;
        if (AppendLinkshellInviteRelationCancel(cancel, relation) != WorldBackendSessionError::None)
        {
            static_cast<void>(linkshellRelationManager_.Delete(relation.groupId));
            continue;
        }
        plan.clientPacketSends.insert(plan.clientPacketSends.end(),
                                      std::make_move_iterator(cancel.clientPacketSends.begin()),
                                      std::make_move_iterator(cancel.clientPacketSends.end()));
    }
    for (auto& [id, session] : zoneSessions_)
    {
        ErasePlayerLinkshellEntryToken(session, groupId);
        if (session.activeLinkshellName == message.name)
        {
            session.activeLinkshellName.clear();
            session.activeLinkshellGroupId = 0;
            session.activeLinkshellCrest   = 0;
            if (session.currentRoute.has_value())
            {
                plan.backendSends.push_back({ *session.currentRoute, bahamut::ipc::LinkshellPlate{ id, 0 }, session.attachmentScope });
            }
        }
    }

    // The shell is already gone durably, so a member whose list cannot be
    // rebuilt loses its retained slots instead of failing the disband.
    for (const WorldLinkshellMember& member : deleted.linkshell->members)
    {
        auto target = zoneSessions_.find(member.characterId);
        if (target == zoneSessions_.end())
        {
            continue;
        }
        WorldBackendSessionPlan refresh;
        if (AppendPlayerLinkshellSlotRefresh(refresh, member.characterId, groupId) != WorldBackendSessionError::None)
        {
            target->second.playerLinkshellEntryTokens.clear();
            target->second.playerLinkshellMembershipGenerations.clear();
            target->second.playerLinkshellSlots.clear();
            refresh.clientPacketSends.clear();
            static_cast<void>(AppendClientPacket(*this,
                                                 refresh,
                                                 member.characterId,
                                                 protocol::map::BuildDeleteGroupPacket(member.characterId, groupId)));
        }
        plan.clientPacketSends.insert(plan.clientPacketSends.end(),
                                      std::make_move_iterator(refresh.clientPacketSends.begin()),
                                      std::make_move_iterator(refresh.clientPacketSends.end()));
    }
    return resultPlan(std::move(plan), kLinkshellDisbandResultSuccess);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendLinkshellChange(
    const bahamut::ipc::LinkshellChange& message)
{
    std::uint32_t sessionId = message.sessionId;
    auto          found     = zoneSessions_.find(sessionId);
    if (found == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    if (linkshellManager_ == nullptr)
    {
        return MakeBackendError(WorldBackendSessionError::UnsupportedPacket, sessionId);
    }

    WorldLinkshellActiveResult active =
        linkshellManager_->SetActiveLinkshell(sessionId, message.lsName);
    if (!active.Succeeded())
    {
        return MakeBackendError(ToBackendSessionError(active.error), sessionId);
    }

    found->second.activeLinkshellName    = message.lsName;
    found->second.activeLinkshellGroupId = active.groupId;
    found->second.activeLinkshellCrest   = 0;

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::LinkshellActiveChanged;
    plan.sessionId = sessionId;

    if (!found->second.currentRoute.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::MissingRoute, sessionId);
    }

    WorldBackendSessionError error = AppendClientPacket(*this,
                                                        plan,
                                                        sessionId,
                                                        BuildWorldActiveLinkshellCache(sessionId, active.groupId));
    if (error != WorldBackendSessionError::None)
    {
        return MakeBackendError(error, sessionId);
    }

    // The map redraws the nameplate crest. The confirmation line is
    // unverified server calibration, so it is not sent.

    std::uint16_t crestIcon = 0;
    if (active.groupId != 0)
    {
        const std::optional<WorldLinkshellSnapshot> linkshell =
            linkshellManager_->GetLinkshellByGroupId(active.groupId);
        crestIcon                          = linkshell.has_value() ? linkshell->crestIcon : 0;
        found->second.activeLinkshellCrest = crestIcon;
    }
    plan.backendSends.push_back(
        BackendSend{ *found->second.currentRoute, bahamut::ipc::LinkshellPlate{ sessionId, crestIcon }, found->second.attachmentScope });
    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendLinkshellLeave(
    const bahamut::ipc::LinkshellLeave& message)
{
    std::uint32_t sessionId = message.sessionId;
    if (!zoneSessions_.contains(sessionId))
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    if (linkshellManager_ == nullptr)
    {
        return MakeBackendError(WorldBackendSessionError::UnsupportedPacket, sessionId);
    }

    std::uint32_t targetId = sessionId;
    if (message.isKicked)
    {
        WorldLinkshellLoadResult loaded =
            linkshellManager_->LoadLinkshellByName(message.lsName);
        if (!loaded.Succeeded() || !loaded.linkshell.has_value())
        {
            return MakeBackendError(ToBackendSessionError(loaded.error), sessionId);
        }

        const WorldLinkshellMember* actor =
            FindLinkshellMember(*loaded.linkshell, sessionId);
        if (actor == nullptr || actor->rank < social::kLinkshellRankLeader)
        {
            return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
        }

        std::optional<std::uint32_t> member =
            linkshellManager_->FindMemberByName(message.lsName, message.kickedName);
        if (!member.has_value())
        {
            return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
        }

        const WorldLinkshellMember* target =
            FindLinkshellMember(*loaded.linkshell, *member);
        if (target == nullptr || target->rank >= actor->rank)
        {
            return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
        }

        targetId = *member;
    }

    WorldLinkshellMutationResult removed =
        linkshellManager_->RemoveMemberFromLinkshell(targetId, message.lsName);
    if (!removed.Succeeded())
    {
        return MakeBackendError(ToBackendSessionError(removed.error), sessionId);
    }

    bool clearedActive = false;
    auto targetSession = zoneSessions_.find(targetId);
    if (targetSession != zoneSessions_.end())
    {
        ErasePlayerLinkshellEntryToken(
            targetSession->second, removed.linkshell->groupId);
        if (targetSession->second.activeLinkshellName == message.lsName)
        {
            clearedActive = true;
            targetSession->second.activeLinkshellName.clear();
            targetSession->second.activeLinkshellGroupId = 0;
            targetSession->second.activeLinkshellCrest   = 0;
        }
    }

    WorldBackendSessionPlan plan{
        message.isKicked
            ? WorldBackendSessionAction::LinkshellMemberKicked
            : WorldBackendSessionAction::LinkshellMemberLeft,
        WorldBackendSessionError::None,
        sessionId
    };
    const WorldBackendSessionError error = AppendPlayerLinkshellSlotRefresh(plan, targetId, removed.linkshell->groupId);
    if (error != WorldBackendSessionError::None)
    {
        // No partial projection was published, so no remaining slot is usable.
        if (targetSession != zoneSessions_.end())
        {
            targetSession->second.playerLinkshellEntryTokens.clear();
            targetSession->second.playerLinkshellMembershipGenerations.clear();
            targetSession->second.playerLinkshellSlots.clear();
        }
        return MakeBackendError(error, sessionId);
    }
    if (clearedActive && targetSession->second.currentRoute.has_value())
    {
        plan.backendSends.push_back({ *targetSession->second.currentRoute, bahamut::ipc::LinkshellPlate{ targetId, 0 }, targetSession->second.attachmentScope });
    }
    const std::uint64_t groupIds[]{ removed.linkshell->groupId };
    static_cast<void>(AppendLinkshellPresenceRefresh(plan, groupIds));
    return plan;
}

WorldBackendSessionError WorldClientSessionRegistry::AppendPlayerLinkshellSlotRefresh(
    WorldBackendSessionPlan& plan,
    std::uint32_t            targetSessionId,
    std::uint64_t            removedGroupId)
{
    auto target = zoneSessions_.find(targetSessionId);
    if (target == zoneSessions_.end())
    {
        return WorldBackendSessionError::None;
    }

    WorldBackendSessionError error = AppendClientPacket(*this,
                                                        plan,
                                                        targetSessionId,
                                                        protocol::map::BuildDeleteGroupPacket(targetSessionId, removedGroupId));
    if (error != WorldBackendSessionError::None)
    {
        return error;
    }
    // Rebuild the recipient's list in its retained slot order after removal.
    for (const std::uint64_t groupId : target->second.playerLinkshellSlots)
    {
        error = AppendClientPacket(*this, plan, targetSessionId, protocol::map::BuildDeleteGroupPacket(targetSessionId, groupId));
        if (error != WorldBackendSessionError::None)
        {
            return error;
        }
    }
    for (const std::uint64_t groupId : target->second.playerLinkshellSlots)
    {
        const auto cache = linkshellManager_->BuildLinkshellCache(
            targetSessionId, target->second.currentZoneId, groupId, IsOnlinePredicate());
        if (!cache.has_value())
        {
            return WorldBackendSessionError::InvalidPacket;
        }
        auto roster = BuildWorldGroupRosterPackets(cache->roster);
        if (!roster.has_value())
        {
            return WorldBackendSessionError::InvalidPacket;
        }
        const auto token = protocol::map::ReadGroupHeaderSelectedEntryToken(roster->front());
        if (!token.has_value() || *token == 0)
        {
            return WorldBackendSessionError::InvalidPacket;
        }
        target->second.playerLinkshellEntryTokens[groupId] = *token;
        for (auto& packet : *roster)
        {
            plan.clientPacketSends.push_back(MakeClientPacketSend(targetSessionId, std::move(packet)));
        }
        error = AppendClientPacket(*this, plan, targetSessionId, protocol::map::BuildSynchGroupWorkValuesPackets(targetSessionId, groupId, "/_init", cache->initWorkValues));
        if (error != WorldBackendSessionError::None)
        {
            return error;
        }
    }
    return AppendClientPacket(*this, plan, targetSessionId, BuildWorldActiveLinkshellCache(targetSessionId, target->second.activeLinkshellGroupId));
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendLinkshellRankChange(
    const bahamut::ipc::LinkshellRankChange& message)
{
    std::uint32_t sessionId = message.sessionId;
    if (!zoneSessions_.contains(sessionId))
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    if (linkshellManager_ == nullptr)
    {
        return MakeBackendError(WorldBackendSessionError::UnsupportedPacket, sessionId);
    }

    WorldLinkshellLoadResult loaded = linkshellManager_->LoadLinkshellByName(message.lsName);
    if (!loaded.Succeeded() || !loaded.linkshell.has_value())
    {
        return MakeBackendError(ToBackendSessionError(loaded.error), sessionId);
    }
    if (loaded.linkshell->masterCharacterId != sessionId)
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    if (message.rank != social::kLinkshellRankGuest &&
        message.rank != social::kLinkshellRankMember &&
        message.rank != social::kLinkshellRankLeader)
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    std::optional<std::uint32_t> member =
        linkshellManager_->FindMemberByName(message.lsName, message.name);
    if (!member.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    if (*member == loaded.linkshell->masterCharacterId)
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    WorldLinkshellMutationResult changed =
        linkshellManager_->ChangeMemberRank(*member, message.lsName, message.rank);
    if (!changed.Succeeded())
    {
        return MakeBackendError(ToBackendSessionError(changed.error), sessionId);
    }

    WorldBackendSessionPlan plan{ WorldBackendSessionAction::LinkshellRankChanged, WorldBackendSessionError::None, sessionId };
    // memberRank carries the ranks and refreshes the open linkshell widgets.
    // xivl-client-structs:docs/linkshell-rank-work-contract.md (Type-20002 rank fields)
    for (const WorldLinkshellMember& target : changed.linkshell->members)
    {
        const auto peer = zoneSessions_.find(target.characterId);
        if (peer == zoneSessions_.end() ||
            !peer->second.playerLinkshellEntryTokens.contains(changed.linkshell->groupId))
        {
            continue;
        }
        const auto cache = linkshellManager_->BuildLinkshellCache(
            target.characterId, peer->second.currentZoneId, changed.linkshell->groupId, IsOnlinePredicate());
        if (!cache.has_value())
        {
            continue;
        }
        static_cast<void>(AppendClientPacket(*this,
                                             plan,
                                             target.characterId,
                                             protocol::map::BuildSynchGroupWorkValuesPackets(target.characterId, changed.linkshell->groupId, "/memberRank", cache->initWorkValues)));
    }
    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendLinkshellInvite(
    const bahamut::ipc::LinkshellInvite& message)
{
    return BuildLinkshellInvitePlan(message.sessionId, message);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendLinkshellInviteCancel(
    const bahamut::ipc::LinkshellInviteCancel& message)
{
    return BuildLinkshellInviteCancelPlan(message.sessionId);
}

bool WorldClientSessionRegistry::IsPlayerLinkshellChatDeliveryAuthorized(
    std::uint32_t sessionId,
    std::uint64_t groupId,
    std::uint32_t entryToken,
    std::uint64_t membershipGeneration) const
{
    if (linkshellManager_ == nullptr)
    {
        return false;
    }

    const std::optional<WorldLinkshellSnapshot> linkshell =
        linkshellManager_->GetLinkshellByGroupId(groupId);
    const std::optional<std::uint32_t> retainedToken =
        GetPlayerLinkshellEntryToken(sessionId, groupId);
    const std::optional<std::uint64_t> retainedGeneration =
        GetPlayerLinkshellMembershipGeneration(sessionId, groupId);
    return linkshell.has_value() && ContainsLinkshellMember(*linkshell, sessionId) &&
           retainedToken.has_value() && *retainedToken == entryToken &&
           retainedGeneration.has_value() &&
           *retainedGeneration == membershipGeneration;
}

WorldBackendSessionPlan WorldClientSessionRegistry::BuildLinkshellCreateResultPlan(
    std::uint32_t       sessionId,
    const WorldSession& session,
    std::int32_t        resultCode,
    std::uint64_t       operationId,
    std::uint64_t       sessionGeneration) const
{
    if (!session.currentRoute.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::MissingRoute, sessionId);
    }

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::LinkshellCreateHandled;
    plan.sessionId = sessionId;
    plan.backendSends.push_back(
        BackendSend{ *session.currentRoute,
                     bahamut::ipc::LinkshellResult{ sessionId, resultCode, operationId, sessionGeneration },
                     session.attachmentScope });
    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::BuildLinkshellInvitePlan(
    std::uint32_t                        sessionId,
    const bahamut::ipc::LinkshellInvite& packet)
{
    auto inviter = zoneSessions_.find(sessionId);
    if (inviter == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::LinkshellInviteDispatched;
    plan.sessionId = sessionId;

    // A name resolves against online sessions by exact match and wins over an actor id.
    std::uint32_t inviteeId = packet.actorId;
    if (!packet.inviteeName.empty())
    {
        inviteeId = partyManager_.FindSessionByName(packet.inviteeName).value_or(0U);
    }

    auto invitee = inviteeId == 0U ? zoneSessions_.end() : zoneSessions_.find(inviteeId);
    if (invitee == zoneSessions_.end())
    {
        WorldBackendSessionError error = AppendClientPacket(*this,
                                                            plan,
                                                            sessionId,
                                                            BuildWorldGameMessage(kLinkshellInviteMissingInviteeTextId));
        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
        return plan;
    }

    if (linkshellManager_ == nullptr)
    {
        return MakeBackendError(WorldBackendSessionError::UnsupportedPacket, sessionId);
    }

    WorldLinkshellLoadResult loaded = linkshellManager_->LoadLinkshellByName(packet.lsName);
    if (!loaded.Succeeded() || !loaded.linkshell.has_value())
    {
        return MakeBackendError(ToBackendSessionError(loaded.error), sessionId);
    }

    const WorldLinkshellSnapshot& linkshell = *loaded.linkshell;
    if (!CanManageLinkshellMembers(linkshell, sessionId))
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }
    if (ContainsLinkshellMember(linkshell, inviteeId))
    {
        std::vector<std::uint8_t> params = MakeStringIntParams(
            GetSessionName(inviteeId).value_or(""),
            1);
        WorldBackendSessionError error = AppendClientPacket(*this,
                                                            plan,
                                                            sessionId,
                                                            BuildWorldGameMessageWithParams(kLinkshellInviteAlreadyMemberTextId, params));
        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
        return plan;
    }

    if (linkshell.members.size() >= social::kLinkshellMaxMembers)
    {
        std::vector<std::uint8_t> params = MakeActorParams(inviteeId);
        WorldBackendSessionError  error  = AppendClientPacket(*this,
                                                              plan,
                                                              sessionId,
                                                              BuildWorldGameMessageWithParams(kLinkshellInviteFullTextId, params));
        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
        return plan;
    }

    if (linkshellRelationManager_.Get(inviteeId).has_value())
    {
        std::vector<std::uint8_t> params = MakeActorParams(inviteeId);
        WorldBackendSessionError  error  = AppendClientPacket(*this,
                                                              plan,
                                                              sessionId,
                                                              BuildWorldGameMessageWithParams(kLinkshellInvitePendingTextId, params));
        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
        return plan;
    }

    WorldGroupRelationResult relation =
        linkshellRelationManager_.Create(
            sessionId,
            inviteeId,
            linkshell.groupId);
    if (!relation.Succeeded() || !relation.relation.has_value())
    {
        return MakeBackendError(ToBackendSessionError(relation.error), sessionId);
    }

    WorldGroupRelationMemberState hostState{
        sessionId,
        GetSessionName(sessionId).value_or(""),
        true
    };
    WorldGroupRelationMemberState otherState{
        inviteeId,
        GetSessionName(inviteeId).value_or(""),
        true
    };

    for (const auto& targetEntry : { std::make_pair(sessionId, &inviter->second),
                                     std::make_pair(inviteeId, &invitee->second) })
    {
        WorldGroupRelationCache cache =
            linkshellRelationManager_.BuildCache(
                targetEntry.first,
                targetEntry.second->currentZoneId,
                *relation.relation,
                hostState,
                otherState);

        std::optional<std::vector<protocol::SubPacket>> roster =
            BuildWorldGroupRosterPackets(cache.roster);
        if (!roster.has_value())
        {
            return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
        }

        for (protocol::SubPacket& rosterPacket : *roster)
        {
            plan.clientPacketSends.push_back(MakeClientPacketSend(targetEntry.first, std::move(rosterPacket)));
        }

        WorldBackendSessionError error = AppendClientPacket(*this,
                                                            plan,
                                                            targetEntry.first,
                                                            protocol::map::BuildSynchGroupWorkValuesPackets(
                                                                targetEntry.first,
                                                                relation.relation->groupId,
                                                                "/_init",
                                                                cache.initWorkValues));
        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
    }

    std::vector<std::uint8_t> inviteeParams =
        MakeIntStringActorParams(1, packet.lsName, sessionId);
    std::vector<std::uint8_t> inviterParams =
        MakeIntNilActorParams(1, inviteeId);

    WorldBackendSessionError inviteeMessage = AppendClientPacket(*this,
                                                                 plan,
                                                                 inviteeId,
                                                                 BuildWorldGameMessageWithParams(kLinkshellInviteReceivedTextId, inviteeParams));
    WorldBackendSessionError inviterMessage = AppendClientPacket(*this,
                                                                 plan,
                                                                 sessionId,
                                                                 BuildWorldGameMessageWithParams(kLinkshellInviteSentTextId, inviterParams));
    if (inviteeMessage != WorldBackendSessionError::None)
    {
        return MakeBackendError(inviteeMessage, sessionId);
    }
    if (inviterMessage != WorldBackendSessionError::None)
    {
        return MakeBackendError(inviterMessage, sessionId);
    }

    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::BuildLinkshellInviteResultPlan(
    std::uint32_t sessionId,
    std::uint32_t resultCode)
{
    auto invitee = zoneSessions_.find(sessionId);
    if (invitee == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    if (linkshellManager_ == nullptr)
    {
        return MakeBackendError(WorldBackendSessionError::UnsupportedPacket, sessionId);
    }

    std::optional<WorldGroupRelationSnapshot> relation =
        linkshellRelationManager_.Get(sessionId);
    if (!relation.has_value() || relation->otherActorId != sessionId)
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    auto                                  inviter = zoneSessions_.find(relation->hostActorId);
    std::optional<WorldLinkshellSnapshot> linkshell =
        linkshellManager_->GetLinkshellByGroupId(relation->topicGroupId);
    if (!linkshell.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::LinkshellInviteResultHandled;
    plan.sessionId = sessionId;

    // The issuer's permission is judged at acceptance, so a rank lowered
    // after the offer clears the invitation instead of admitting the invitee.
    if (resultCode == 1 && !CanManageLinkshellMembers(*linkshell, relation->hostActorId))
    {
        const WorldBackendSessionError error = AppendLinkshellInviteRelationCancel(plan, *relation);
        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
        return plan;
    }

    if (resultCode == 1)
    {
        WorldLinkshellMembershipLoadResult memberships =
            linkshellManager_->LoadPlayerLinkshellMemberships(sessionId);
        if (!memberships.Succeeded())
        {
            return MakeBackendError(ToBackendSessionError(memberships.error), sessionId);
        }

        if (memberships.linkshells.size() >= kLinkshellMaxAllowed)
        {
            std::vector<std::uint8_t> params = MakeActorParams(sessionId);
            WorldBackendSessionError  error  = AppendClientPacket(*this,
                                                                  plan,
                                                                  sessionId,
                                                                  BuildWorldGameMessageWithParams(kLinkshellInviteMaxMembershipsTextId, params));
            if (error != WorldBackendSessionError::None)
            {
                return MakeBackendError(error, sessionId);
            }
        }
        else if (linkshell->members.size() >= social::kLinkshellMaxMembers)
        {
            if (inviter != zoneSessions_.end())
            {
                std::vector<std::uint8_t> params = MakeActorParams(sessionId);
                WorldBackendSessionError  error  = AppendClientPacket(*this,
                                                                      plan,
                                                                      relation->hostActorId,
                                                                      BuildWorldGameMessageWithParams(kLinkshellInviteFullTextId, params));
                if (error != WorldBackendSessionError::None)
                {
                    return MakeBackendError(error, sessionId);
                }
            }
        }
        else
        {
            WorldLinkshellMutationResult added =
                linkshellManager_->AddMemberToLinkshell(sessionId, linkshell->name);
            if (!added.Succeeded() || !added.linkshell.has_value())
            {
                return MakeBackendError(ToBackendSessionError(added.error), sessionId);
            }

            linkshell = added.linkshell;
            for (const WorldLinkshellMember& member : linkshell->members)
            {
                auto memberSession = zoneSessions_.find(member.characterId);
                if (memberSession == zoneSessions_.end())
                {
                    continue;
                }

                std::optional<WorldLinkshellCache> cache =
                    linkshellManager_->BuildLinkshellCache(
                        member.characterId,
                        memberSession->second.currentZoneId,
                        linkshell->groupId,
                        IsOnlinePredicate());
                if (!cache.has_value())
                {
                    return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
                }

                std::optional<std::vector<protocol::SubPacket>> roster =
                    BuildWorldGroupRosterPackets(cache->roster);
                if (!roster.has_value())
                {
                    return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
                }

                const std::optional<std::uint32_t> selectedEntryToken =
                    protocol::map::ReadGroupHeaderSelectedEntryToken((*roster)[0]);
                if (!selectedEntryToken.has_value() || *selectedEntryToken == 0)
                {
                    return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
                }

                RetainPlayerLinkshellEntryToken(
                    memberSession->second,
                    linkshell->groupId,
                    *selectedEntryToken,
                    nextPlayerLinkshellMembershipGeneration_);

                for (protocol::SubPacket& packetToSend : *roster)
                {
                    plan.clientPacketSends.push_back(MakeClientPacketSend(member.characterId, std::move(packetToSend)));
                }
            }

            for (const WorldLinkshellMember& member : linkshell->members)
            {
                auto memberSession = zoneSessions_.find(member.characterId);
                if (memberSession == zoneSessions_.end())
                {
                    continue;
                }

                WorldBackendSessionError error = WorldBackendSessionError::None;
                if (member.characterId == sessionId)
                {
                    std::vector<std::uint8_t> params =
                        MakeIntActorStringParams(0, sessionId, linkshell->name);
                    error = AppendClientPacket(*this,
                                               plan,
                                               member.characterId,
                                               BuildWorldGameMessageWithParams(kLinkshellInviteJoinedSelfTextId, params));
                }
                else
                {
                    std::vector<std::uint8_t> params = MakeIntStringStringParams(
                        0,
                        GetSessionName(sessionId).value_or(""),
                        linkshell->name);
                    error = AppendClientPacket(*this,
                                               plan,
                                               member.characterId,
                                               BuildWorldGameMessageWithParams(kLinkshellInviteJoinedOtherTextId, params));
                }

                if (error != WorldBackendSessionError::None)
                {
                    return MakeBackendError(error, sessionId);
                }
            }
        }
    }
    else
    {
        WorldBackendSessionError inviteeMessage = AppendClientPacket(*this,
                                                                     plan,
                                                                     sessionId,
                                                                     BuildWorldGameMessage(kLinkshellInviteDeclinedSelfTextId));
        if (inviteeMessage != WorldBackendSessionError::None)
        {
            return MakeBackendError(inviteeMessage, sessionId);
        }

        if (inviter != zoneSessions_.end())
        {
            WorldBackendSessionError inviterMessage = AppendClientPacket(*this,
                                                                         plan,
                                                                         relation->hostActorId,
                                                                         BuildWorldGameMessage(kLinkshellInviteDeclinedHostTextId));
            if (inviterMessage != WorldBackendSessionError::None)
            {
                return MakeBackendError(inviterMessage, sessionId);
            }
        }
    }

    for (std::uint32_t targetId : { relation->hostActorId, relation->otherActorId })
    {
        if (!zoneSessions_.contains(targetId))
        {
            continue;
        }

        WorldBackendSessionError error = AppendClientPacket(*this,
                                                            plan,
                                                            targetId,
                                                            protocol::map::BuildDeleteGroupPacket(targetId, relation->groupId));
        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
    }

    // An answered invite frees both sides for the next invitation.
    [[maybe_unused]] const bool deletedRelation =
        linkshellRelationManager_.Delete(relation->groupId);
    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::BuildLinkshellInviteCancelPlan(
    std::uint32_t sessionId)
{
    auto inviter = zoneSessions_.find(sessionId);
    if (inviter == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    std::optional<WorldGroupRelationSnapshot> relation =
        linkshellRelationManager_.Get(sessionId);
    if (!relation.has_value() || relation->hostActorId != sessionId)
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::LinkshellInviteCanceled;
    plan.sessionId = sessionId;

    const WorldBackendSessionError error = AppendLinkshellInviteRelationCancel(plan, *relation);
    if (error != WorldBackendSessionError::None)
    {
        return MakeBackendError(error, sessionId);
    }
    return plan;
}

WorldBackendSessionError WorldClientSessionRegistry::AppendLinkshellInviteRelationCancel(
    WorldBackendSessionPlan&          plan,
    const WorldGroupRelationSnapshot& relation)
{
    for (const auto& [targetId, textId] : { std::make_pair(relation.hostActorId, kLinkshellInviteCancelHostTextId),
                                            std::make_pair(relation.otherActorId, kLinkshellInviteCancelOtherTextId) })
    {
        if (!zoneSessions_.contains(targetId))
        {
            continue;
        }

        const WorldBackendSessionError error = AppendClientPacket(*this, plan, targetId, BuildWorldGameMessage(textId));
        if (error != WorldBackendSessionError::None)
        {
            return error;
        }
    }

    [[maybe_unused]] const bool deletedRelation =
        linkshellRelationManager_.Delete(relation.groupId);
    for (std::uint32_t targetId : { relation.hostActorId, relation.otherActorId })
    {
        if (!zoneSessions_.contains(targetId))
        {
            continue;
        }

        const WorldBackendSessionError error = AppendClientPacket(*this,
                                                                  plan,
                                                                  targetId,
                                                                  protocol::map::BuildDeleteGroupPacket(targetId, relation.groupId));
        if (error != WorldBackendSessionError::None)
        {
            return error;
        }
    }

    return WorldBackendSessionError::None;
}

} // namespace bahamut::world
