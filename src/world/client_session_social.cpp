#include "client_session.h"
#include "client_session_internal.h"

#include "social/character_social.h"

#include "group/world_group_cache.h"
#include "log/log.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"
#include "protocol/game/c2s/0x01c5_recruiter_state_request.h"
#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"
#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"
#include "protocol/game/c2s/0x01c8_recruitment_details_request.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x00c9_selected_group_chat.h"
#include "protocol/game/s2c/0x012f_kick_event.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/s2c/0x0146_inventory_set_begin.h"
#include "protocol/game/s2c/0x0147_inventory_set_end.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x01c3_start_recruiting_response.h"
#include "protocol/game/s2c/0x01c4_end_recruitment.h"
#include "protocol/game/s2c/0x01c5_recruiter_state.h"
#include "protocol/game/s2c/0x01c7_recruitment_search_results.h"
#include "protocol/game/s2c/0x01c8_current_recruitment_details.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"
#include "protocol/packet_route.h"
#include "route/character_zone.h"
#include "settings.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::world
{
namespace
{

// Server calibration: party lifecycle text ids.
inline constexpr std::uint16_t kPartyInviteReceivedTextId = 30430;
inline constexpr std::uint16_t kPartyInviteSentTextId     = 30433;
inline constexpr std::uint16_t kPartyMemberJoinedTextId   = 30427;
inline constexpr std::uint16_t kPartyInviteRefusedTextId  = 30573;

// Rows and recipients. Leave sends 30431 to the remaining members and the
// leaver; oust sends 30410 to the ousted member and 30428 to the rest; disband
// sends 30401 to every former member; promote sends 30429 to all.
inline constexpr std::uint16_t kPartyDisbandedTextId     = 30401;
inline constexpr std::uint16_t kPartyYouOustedTextId     = 30410;
inline constexpr std::uint16_t kPartyMemberOustedTextId  = 30428;
inline constexpr std::uint16_t kPartyLeaderChangedTextId = 30429;
inline constexpr std::uint16_t kPartyMemberLeftTextId    = 30431;

// bahamut:data/game_messages.yaml, messages 30561 and 30511.
inline constexpr std::uint16_t kPartyInviteFullTextId           = 30561;
inline constexpr std::uint16_t kPartyInviteAnotherPendingTextId = 30569;

// Generic refusals stand in for content-specific recruitment text.
inline constexpr std::uint16_t kRecruitmentPostContentRefusedTextId = 30526;

// Offer texts carry the other trader as an actor param. Server calibration: text ids.

inline constexpr std::uint16_t kTradeOfferSentTextId     = 25101;
inline constexpr std::uint16_t kTradeOfferReceivedTextId = 25037;
// Refusal rows read by the offering player. Which cause gets which row is INFERRED.
// xivl-decomp:docs/script/player-trade-refusals-and-gates.md#worldmaster-rows
inline constexpr std::uint16_t kTradeOfferFailedTextId            = 25038;
inline constexpr std::uint16_t kTradeOfferTargetUnreachableTextId = 25042;
inline constexpr std::uint16_t kTradeOfferSelfTextId              = 25043;
inline constexpr std::uint16_t kTradeOfferTargetBusyTextId        = 25044;
inline constexpr std::uint16_t kTradeOfferAlreadyTradingTextId    = 25045;
// Accept opens the stock widget with an empty 0xFD offer package per trader,
// inviter first, then kicks commandContent as type 0 with (nil, nil, nil, 16).
// Server calibration: the widget argument 16.

inline constexpr std::uint32_t    kTradeExecuteCommandActorId   = 0xA0F05E9A;
inline constexpr std::string_view kTradeExecuteEventName        = "commandContent";
inline constexpr std::uint8_t     kTradeExecuteEventType        = 0;
inline constexpr std::int32_t     kTradeExecuteWidgetArg        = 16;
inline constexpr std::uint16_t    kTradeOfferingPackageId       = 0x00FD;
inline constexpr std::uint16_t    kTradeOfferingPackageCapacity = 4;
// Server calibration: server-selected text. Offline and blocking targets
// share it so a block is not disclosed.

inline constexpr std::string_view kTellUndeliverableText = "Unable to send tell. Player not found.";

[[nodiscard]] bool EqualsIgnoreAsciiCase(std::string_view left, std::string_view right)
{
    return left.size() == right.size() &&
           std::equal(
               left.begin(),
               left.end(),
               right.begin(),
               [](char a, char b)
               {
                   const auto lower = [](char c)
                   {
                       return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
                   };
                   return lower(a) == lower(b);
               });
}

WorldBackendSessionAction ToBackendSessionAction(WorldPartyOperation operation)
{
    switch (operation)
    {
        case WorldPartyOperation::None:
            return WorldBackendSessionAction::None;
        case WorldPartyOperation::PartyInviteByName:
        case WorldPartyOperation::PartyInviteByActorId:
            return WorldBackendSessionAction::PartyInviteDispatched;
        case WorldPartyOperation::PartyInviteAccepted:
        case WorldPartyOperation::PartyInviteRejected:
            return WorldBackendSessionAction::PartyInviteResultHandled;
        case WorldPartyOperation::PartyLeaderPromoted:
            return WorldBackendSessionAction::PartyLeaderPromoted;
        case WorldPartyOperation::PartyMemberOusted:
            return WorldBackendSessionAction::PartyMemberOusted;
        case WorldPartyOperation::PartyLeft:
            return WorldBackendSessionAction::PartyLeft;
        case WorldPartyOperation::PartyDisbanded:
            return WorldBackendSessionAction::PartyDisbanded;
    }

    return WorldBackendSessionAction::None;
}

[[nodiscard]] protocol::map::GroupMember MakePartyMember(
    std::uint32_t    actorId,
    std::string_view name,
    bool             isOnline)
{
    protocol::map::GroupMember member;
    member.actorId       = actorId;
    member.localizedName = -1;
    member.unknown2      = 0;
    member.flag1         = false;
    member.isOnline      = isOnline;
    member.name          = std::string(name);
    return member;
}

[[nodiscard]] std::vector<std::uint8_t> MakeStringParams(std::string_view text)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaString(bytes, text);
    AppendLuaEnd(bytes);
    return bytes;
}

} // namespace

std::optional<std::vector<WorldClientPacketSend>> BuildWorldSelectedGroupChatSends(
    std::string_view                                 senderName,
    std::string_view                                 message,
    std::span<const WorldSelectedGroupChatRecipient> recipients,
    std::uint32_t                                    senderActorId)
{
    std::vector<WorldClientPacketSend> sends;
    sends.reserve(recipients.size());
    for (const WorldSelectedGroupChatRecipient& recipient : recipients)
    {
        std::optional<protocol::SubPacket> packet;
        if (recipient.groupKind == WorldClientPacketSend::SelectedGroupAuthorization::Kind::PlayerLinkshell)
        {
            if (recipient.targetChannel != WorldClientChannel::Zone ||
                !recipient.linkshellSlot.has_value() || *recipient.linkshellSlot >= kLinkshellMaxAllowed)
            {
                return std::nullopt;
            }
            packet = protocol::map::BuildSendMessagePacket(
                senderActorId, 5 + *recipient.linkshellSlot, senderName, message);
        }
        else
        {
            if (recipient.targetChannel != WorldClientChannel::Chat)
            {
                return std::nullopt;
            }
            packet = protocol::world::BuildSelectedGroupChatMessagePacket(
                recipient.entryToken, senderName, message);
        }
        if (!packet.has_value())
        {
            return std::nullopt;
        }

        StampGameMessageTimestamp(*packet);
        sends.push_back(
            { recipient.sessionId,
              std::move(*packet),
              recipient.targetChannel,
              WorldClientPacketSend::SelectedGroupAuthorization{
                  recipient.groupKind,
                  recipient.groupId,
                  recipient.membershipGeneration,
                  recipient.entryToken,
                  recipient.sessionId,
                  recipient.targetChannel,
                  recipient.sessionGeneration,
                  recipient.linkshellSlot },
              std::nullopt,
              recipient.scope });
    }

    return sends;
}

std::optional<WorldPartySnapshot> WorldClientSessionRegistry::GetPartySnapshot(std::uint32_t sessionId) const
{
    return partyManager_.GetPartySnapshot(sessionId);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendPartyInvite(
    const bahamut::ipc::PartyInvite& message)
{
    std::uint32_t    sessionId = message.sessionId;
    WorldPartyResult partyResult;
    if (message.command == bahamut::ipc::kPartyJoinRecruitmentCommand)
    {
        WorldBackendSessionPlan plan;
        plan.sessionId       = sessionId;
        plan.recruitmentWork = WorldRecruitmentWork{ sessionId, true, message.recruitmentContentRestricted, {}, message.name };
        return plan;
    }
    else if (message.command == bahamut::ipc::kPartyInviteByActorIdCommand)
    {
        partyResult = message.recruitmentContentRestricted
                          ? WorldPartyResult{ WorldPartyOperation::PartyInviteByActorId, WorldPartyError::InvalidOperation, sessionId, message.actorId, {} }
                          : partyManager_.InviteByActorId(sessionId, message.actorId);
    }
    else if (message.command == bahamut::ipc::kPartyInviteByNameCommand)
    {
        partyResult = message.recruitmentContentRestricted
                          ? WorldPartyResult{ WorldPartyOperation::PartyInviteByName, WorldPartyError::InvalidOperation, sessionId, 0, {} }
                          : partyManager_.InviteByName(sessionId, message.name);
    }
    else
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    return BuildPartyBackendPlan(sessionId, partyResult);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendSocialQuery(
    const bahamut::ipc::ClientPacketRelay& message)
{
    const auto sessionId = message.sessionId;
    if (!zoneSessions_.contains(sessionId))
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }
    const auto stream = protocol::ParseSubPacketStream(message.stream);
    if (!stream.Succeeded() || stream.packets.size() != 1 ||
        stream.packets[0].header.sourceId != sessionId)
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }
    const auto& packet = stream.packets[0];
    const auto  opcode = packet.GameOpcode();
    if (!opcode.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }
    std::optional<protocol::SubPacket> answer;
    switch (static_cast<protocol::MapClientOpcode>(*opcode))
    {
        case protocol::MapClientOpcode::StartRecruitingRequest:
        {
            const auto request = protocol::map::ParseStartRecruitingRequestPacket(packet);
            if (!request.Succeeded())
            {
                break;
            }
            answer = protocol::map::BuildStartRecruitingResponsePacket(sessionId,
                                                                       !message.recruitmentContentRestricted &&
                                                                           partyManager_.StartRecruitment(sessionId, *request.packet));
            break;
        }
        case protocol::MapClientOpcode::EndRecruitingRequest:
        {
            if (!protocol::map::ParseEndRecruitingRequestPacket(packet).Succeeded())
            {
                break;
            }
            partyManager_.EndRecruitment(sessionId);
            answer = protocol::map::BuildEndRecruitmentPacket(sessionId);
            break;
        }
        case protocol::MapClientOpcode::RecruiterStateRequest:
        {
            if (!protocol::map::ParseRecruiterStateRequestPacket(packet).Succeeded())
            {
                break;
            }
            const auto state = partyManager_.RecruitmentState(sessionId);
            const auto key   = state.has_value() ? static_cast<std::uint64_t>(state->key[0]) |
                                                       (static_cast<std::uint64_t>(state->key[1]) << 32)
                                                 : 0;
            answer           = protocol::map::BuildRecruiterStatePacket(sessionId, state.has_value(), state.has_value() && state->key[2] == sessionId, key);
            break;
        }
        case protocol::MapClientOpcode::RecruitingAccepted:
        {
            const auto request = protocol::map::ParseRecruitingAcceptedPacket(packet);
            if (!request.Succeeded())
            {
                break;
            }
            WorldBackendSessionPlan plan;
            plan.sessionId       = sessionId;
            plan.recruitmentWork = WorldRecruitmentWork{ sessionId, false, message.recruitmentContentRestricted, *request.packet, {} };
            return plan;
        }
        case protocol::MapClientOpcode::RecruitmentSearchRequest:
        {
            const auto request = protocol::map::ParseRecruitmentSearchRequestPacket(packet);
            if (!request.Succeeded())
            {
                break;
            }
            const auto results = partyManager_.SearchRecruitment(*request.packet);
            answer             = protocol::map::BuildRecruitmentSearchResultsPacket(sessionId, results.rows, results.totalCount);
            break;
        }
        case protocol::MapClientOpcode::RecruitmentDetailsRequest:
        {
            const auto request = protocol::map::ParseRecruitmentDetailsRequestPacket(packet);
            if (!request.Succeeded())
            {
                break;
            }
            // The two echoed row words form an opaque server-owned lookup key.
            // xivl-decomp:docs/net/recruitment-1c8-caller-inputs.md#selected-row-path
            const auto details = partyManager_.RecruitmentDetails(request.packet->recruitmentId);
            answer             = details.has_value() ? protocol::map::BuildCurrentRecruitmentDetailsPacket(sessionId, *details) : protocol::map::BuildEmptyCurrentRecruitmentDetailsPacket(sessionId);
            break;
        }
        default:
            break;
    }
    if (!answer.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }
    WorldBackendSessionPlan plan;
    plan.sessionId = sessionId;
    auto error     = AppendClientPacket(*this, plan, sessionId, std::move(answer));
    if (error == WorldBackendSessionError::None && message.recruitmentContentRestricted &&
        *opcode == static_cast<std::uint16_t>(protocol::MapClientOpcode::StartRecruitingRequest))
    {
        error = AppendClientPacket(*this, plan, sessionId, BuildWorldGameMessage(kRecruitmentPostContentRefusedTextId));
    }
    if (error == WorldBackendSessionError::None)
    {
        // The client has one recruitment operation word, so a push would overwrite the reply.
        // xivl-decomp:docs/net/recruitment-request-reply-contract.md#one-operation-word
        error = AppendRecruitmentStateResets(plan, std::chrono::steady_clock::now(), sessionId);
    }
    return error == WorldBackendSessionError::None ? plan : MakeBackendError(error, sessionId);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendPartyModify(
    const bahamut::ipc::PartyModify& message)
{
    std::uint32_t sessionId = message.sessionId;

    // ActorId form PartyModify commands carry a +2 offset. Undo it before dispatch.
    const bool isActorForm = message.name.empty();
    if (isActorForm && message.command < bahamut::ipc::kPartyPromoteByActorIdCommand)
    {
        ShowWarningFmt(
            "ipc: dropped PartyModify with actor form and command {} for session {}",
            message.command,
            sessionId);
        return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
    }

    WorldPartyResult partyResult;
    if (message.command == bahamut::ipc::kPartyPromoteByNameCommand)
    {
        partyResult = partyManager_.PromoteByName(sessionId, message.name);
    }
    else if (message.command == bahamut::ipc::kPartyOustByNameCommand)
    {
        partyResult = partyManager_.OustByName(sessionId, message.name);
    }
    else if (message.command == bahamut::ipc::kPartyPromoteByActorIdCommand)
    {
        partyResult = partyManager_.PromoteByActorId(sessionId, message.actorId);
    }
    else if (message.command == bahamut::ipc::kPartyOustByActorIdCommand)
    {
        partyResult = partyManager_.OustByActorId(sessionId, message.actorId);
    }
    else
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    return BuildPartyBackendPlan(sessionId, partyResult);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendPartyLeave(
    const bahamut::ipc::PartyLeave& message)
{
    std::uint32_t    sessionId   = message.sessionId;
    WorldPartyResult partyResult = message.isDisband
                                       ? partyManager_.Disband(sessionId)
                                       : partyManager_.Leave(sessionId);

    return BuildPartyBackendPlan(sessionId, partyResult);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendTrustAdd(
    const bahamut::ipc::TrustAdd& message)
{
    const WorldPartyResult partyResult =
        partyManager_.AddTrustMember(message.leaderSessionId, message.trustActorId, message.displayName);
    return BuildPartyBackendPlan(message.leaderSessionId, partyResult);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendTrustRemove(
    const bahamut::ipc::TrustRemove& message)
{
    const std::optional<std::uint32_t> owner = partyManager_.GetTrustOwner(message.trustActorId);
    if (!owner.has_value())
    {
        WorldBackendSessionPlan plan;
        plan.sessionId = message.leaderSessionId;
        return plan;
    }
    if (*owner != message.leaderSessionId)
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, message.leaderSessionId);
    }

    const WorldPartyResult partyResult =
        partyManager_.RemoveTrustMember(message.leaderSessionId, message.trustActorId);
    return BuildPartyBackendPlan(message.leaderSessionId, partyResult);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendRetainerRosterChanged(
    const bahamut::ipc::RetainerRosterChanged& message)
{
    auto session = zoneSessions_.find(message.sessionId);
    if (session == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, message.sessionId);
    }
    if (retainerGroupManager_ == nullptr)
    {
        return MakeBackendError(WorldBackendSessionError::None, message.sessionId);
    }

    WorldRetainerGroupLoadResult reloaded = retainerGroupManager_->ReloadRetainerGroup(message.sessionId);
    if (!reloaded.Succeeded() || !reloaded.group.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, message.sessionId);
    }
    std::optional<WorldRetainerGroupCache> cache =
        retainerGroupManager_->BuildRetainerGroupCache(
            message.sessionId,
            session->second.currentZoneId,
            reloaded.group->groupId);
    if (!cache.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, message.sessionId);
    }
    std::optional<std::vector<protocol::SubPacket>> roster = BuildWorldGroupRosterPackets(cache->roster);
    if (!roster.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, message.sessionId);
    }

    WorldBackendSessionPlan plan;
    plan.sessionId = message.sessionId;
    for (protocol::SubPacket& packet : *roster)
    {
        plan.clientPacketSends.push_back(MakeClientPacketSend(message.sessionId, std::move(packet)));
    }
    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendTradeOffer(
    const bahamut::ipc::TradeOffer& message)
{
    auto host = zoneSessions_.find(message.sessionId);
    if (host == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, message.sessionId);
    }
    if (!host->second.currentRoute.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::MissingRoute, message.sessionId);
    }

    const auto refuse = [this, &message](std::uint16_t textId)
    {
        WorldBackendSessionPlan refused;
        refused.sessionId = message.sessionId;
        const auto error  = AppendClientPacket(*this, refused, message.sessionId, BuildWorldGameMessage(textId));
        return error == WorldBackendSessionError::None ? refused : MakeBackendError(error, message.sessionId);
    };

    const std::uint32_t otherActorId =
        message.actorId != 0 ? message.actorId : partyManager_.FindSessionByName(message.name).value_or(0U);
    if (otherActorId == message.sessionId)
    {
        return refuse(kTradeOfferSelfTextId);
    }
    if (tradeRelationManager_.Get(message.sessionId).has_value())
    {
        return refuse(kTradeOfferAlreadyTradingTextId);
    }

    // MapRuntime::StartTradeTransaction requires both sessions on its map, so do not
    // create a world relation that cannot be synchronized atomically.
    const auto other = zoneSessions_.find(otherActorId);
    if (other == zoneSessions_.end() || other->second.currentRoute != host->second.currentRoute)
    {
        return refuse(kTradeOfferTargetUnreachableTextId);
    }
    if (tradeRelationManager_.Get(otherActorId).has_value())
    {
        return refuse(kTradeOfferTargetBusyTextId);
    }

    WorldGroupRelationResult relation =
        tradeRelationManager_.Create(message.sessionId, otherActorId);
    if (!relation.Succeeded() || !relation.relation.has_value())
    {
        return refuse(kTradeOfferFailedTextId);
    }

    WorldGroupRelationMemberState hostState{
        message.sessionId,
        GetSessionName(message.sessionId).value_or(""),
        true
    };
    WorldGroupRelationMemberState otherState{
        otherActorId,
        GetSessionName(otherActorId).value_or(""),
        true
    };

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::TradeRelationCreated;
    plan.sessionId = message.sessionId;

    const WorldGroupRelationCache cache =
        tradeRelationManager_.BuildCache(
            message.sessionId,
            host->second.currentZoneId,
            *relation.relation,
            hostState,
            otherState);

    for (std::uint32_t targetId : { message.sessionId, otherActorId })
    {
        const auto target = zoneSessions_.find(targetId);
        if (target == zoneSessions_.end())
        {
            static_cast<void>(tradeRelationManager_.Delete(relation.relation->groupId));
            return MakeBackendError(WorldBackendSessionError::MissingSession, message.sessionId);
        }

        WorldGroupRelationCache targetCache = cache;
        targetCache.roster.playerActorId    = targetId;
        targetCache.roster.locationCode     = target->second.currentZoneId;

        std::optional<std::vector<protocol::SubPacket>> roster =
            BuildWorldGroupRosterPackets(targetCache.roster);
        if (!roster.has_value())
        {
            static_cast<void>(tradeRelationManager_.Delete(relation.relation->groupId));
            return MakeBackendError(WorldBackendSessionError::InvalidPacket, message.sessionId);
        }

        for (protocol::SubPacket& packet : *roster)
        {
            plan.clientPacketSends.push_back(MakeClientPacketSend(targetId, std::move(packet)));
        }

        const bool                      isHost = targetId == message.sessionId;
        const std::vector<std::uint8_t> offerParams =
            MakeActorParams(isHost ? otherActorId : message.sessionId);
        WorldBackendSessionError error = AppendClientPacket(*this,
                                                            plan,
                                                            targetId,
                                                            BuildWorldGameMessageWithParams(
                                                                isHost ? kTradeOfferSentTextId : kTradeOfferReceivedTextId,
                                                                offerParams));
        if (error == WorldBackendSessionError::None)
        {
            error = AppendClientPacket(*this,
                                       plan,
                                       targetId,
                                       protocol::map::BuildSynchGroupWorkValuesPackets(
                                           targetId,
                                           relation.relation->groupId,
                                           "/_init",
                                           targetCache.initWorkValues));
        }
        if (error != WorldBackendSessionError::None)
        {
            static_cast<void>(tradeRelationManager_.Delete(relation.relation->groupId));
            return MakeBackendError(error, message.sessionId);
        }
    }

    plan.backendSends.push_back({ *host->second.currentRoute,
                                  bahamut::ipc::TradeSync{
                                      relation.relation->groupId,
                                      message.sessionId,
                                      otherActorId },
                                  host->second.attachmentScope });
    return plan;
}

WorldBackendSessionError WorldClientSessionRegistry::AppendTradeRelationDelete(
    WorldBackendSessionPlan&          plan,
    const WorldGroupRelationSnapshot& relation)
{
    for (std::uint32_t targetId : { relation.hostActorId, relation.otherActorId })
    {
        const auto target = zoneSessions_.find(targetId);
        if (target == zoneSessions_.end())
        {
            continue;
        }

        const auto error = AppendClientPacket(*this,
                                              plan,
                                              targetId,
                                              protocol::map::BuildDeleteGroupPacket(targetId, relation.groupId));
        if (error != WorldBackendSessionError::None)
        {
            return error;
        }
        if (relation.accepted)
        {
            target->second.pendingTradeRosterDeletes.push_back(relation.groupId);
        }
    }
    return WorldBackendSessionError::None;
}

void WorldClientSessionRegistry::NoteTradeRosterDeleteSerialized(std::uint32_t sessionId, std::uint64_t groupId)
{
    if (const auto target = zoneSessions_.find(sessionId); target != zoneSessions_.end())
    {
        std::erase(target->second.pendingTradeRosterDeletes, groupId);
    }
}

void WorldClientSessionRegistry::ReleaseDepartingTradeRelation(
    WorldBackendSessionPlan& plan,
    std::uint32_t            sessionId)
{
    const auto relation = tradeRelationManager_.Get(sessionId);
    if (relation && tradeRelationManager_.Delete(relation->groupId) && relation->accepted)
    {
        static_cast<void>(AppendTradeRelationDelete(plan, *relation));
    }
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendTradeCancel(
    const bahamut::ipc::TradeCancel& message)
{
    auto session = zoneSessions_.find(message.sessionId);
    if (session == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, message.sessionId);
    }

    std::optional<WorldGroupRelationSnapshot> relation =
        tradeRelationManager_.Get(message.sessionId);
    if (!relation.has_value())
    {
        WorldBackendSessionPlan plan;
        plan.action    = WorldBackendSessionAction::TradeRelationCanceled;
        plan.sessionId = message.sessionId;
        return plan;
    }

    if (message.relationGroupId == 0 ||
        message.relationGroupId != relation->groupId)
    {
        WorldBackendSessionPlan plan;
        plan.action    = WorldBackendSessionAction::TradeRelationCanceled;
        plan.sessionId = message.sessionId;
        return plan;
    }

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::TradeRelationCanceled;
    plan.sessionId = message.sessionId;

    if (!tradeRelationManager_.Delete(relation->groupId))
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, message.sessionId);
    }

    if (const auto error = AppendTradeRelationDelete(plan, *relation);
        error != WorldBackendSessionError::None)
    {
        return MakeBackendError(error, message.sessionId);
    }

    for (std::uint32_t targetId : { relation->hostActorId, relation->otherActorId })
    {
        auto target = zoneSessions_.find(targetId);
        if (target == zoneSessions_.end() || !target->second.currentRoute.has_value())
        {
            continue;
        }

        plan.backendSends.push_back({ *target->second.currentRoute,
                                      bahamut::ipc::TradeSync{
                                          relation->groupId,
                                          targetId,
                                          0,
                                          true },
                                      target->second.attachmentScope });
    }

    return plan;
}

// Keep the accepted relation in World custody until its matching terminal
// map completion or cancellation, preventing an overlapping trade.
WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendTradeAccept(
    const bahamut::ipc::TradeAccept& message)
{
    if (!zoneSessions_.contains(message.sessionId))
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, message.sessionId);
    }

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::TradeRelationAccepted;
    plan.sessionId = message.sessionId;

    // Only the invitee's confirmation opens the trade.
    std::optional<WorldGroupRelationSnapshot> relation =
        tradeRelationManager_.Get(message.sessionId);
    if (!relation.has_value() || relation->otherActorId != message.sessionId ||
        message.relationGroupId == 0 || relation->groupId != message.relationGroupId || relation->accepted)
    {
        return plan;
    }

    const auto host  = zoneSessions_.find(relation->hostActorId);
    const auto other = zoneSessions_.find(relation->otherActorId);
    if (host == zoneSessions_.end() || other == zoneSessions_.end() ||
        !host->second.currentRoute.has_value() || !other->second.currentRoute.has_value() ||
        *host->second.currentRoute != *other->second.currentRoute)
    {
        return ApplyBackendTradeCancel(
            bahamut::ipc::TradeCancel{ message.sessionId, relation->groupId });
    }

    std::vector<std::uint8_t> kickParams;
    AppendLuaNil(kickParams);
    AppendLuaNil(kickParams);
    AppendLuaNil(kickParams);
    AppendLuaInt32(kickParams, kTradeExecuteWidgetArg);
    for (int index = 0; index < 5; ++index)
    {
        AppendLuaNil(kickParams);
    }
    AppendLuaEnd(kickParams);

    // AUTHORED: retire the invitation before opening the widget that reads the retained roster.
    // https://github.com/XIVLegacy/xivl-client-scripts/blob/7d9b80d03752cb808916b5c3dee05dab665439b3/docs/player-trade-lifecycle.md#L38-L53
    // https://github.com/XIVLegacy/xivl-client-scripts/blob/697ce2f4d0b49d0cc8401f9474af5f22ec1a0506/docs/player-trade-lifecycle.md#L334-L355
    const protocol::map::GroupWorkValue inactiveInvitation[] = {
        protocol::map::MakeGroupWorkUInt32(hash::MurmurHash2("work._globalTemp.variableCommand"), kInactiveTradeInvitationVariation)
    };
    for (std::uint32_t targetId : { relation->hostActorId, relation->otherActorId })
    {
        WorldBackendSessionError error = AppendClientPacket(*this,
                                                            plan,
                                                            targetId,
                                                            protocol::map::BuildSynchGroupWorkValuesPacket(
                                                                targetId, relation->groupId, "work/confirmGroupCommand", inactiveInvitation));

        for (std::uint32_t ownerId : { relation->hostActorId, relation->otherActorId })
        {
            if (error == WorldBackendSessionError::None)
            {
                error = AppendClientPacket(*this,
                                           plan,
                                           targetId,
                                           protocol::map::BuildInventoryBeginChangePacket(ownerId, true));
            }
            if (error == WorldBackendSessionError::None)
            {
                error = AppendClientPacket(*this,
                                           plan,
                                           targetId,
                                           protocol::map::BuildInventorySetBeginPacket(
                                               ownerId,
                                               kTradeOfferingPackageCapacity,
                                               kTradeOfferingPackageId));
            }
            if (error == WorldBackendSessionError::None)
            {
                error = AppendClientPacket(*this,
                                           plan,
                                           targetId,
                                           protocol::map::BuildInventorySetEndPacket(ownerId));
            }
            if (error == WorldBackendSessionError::None)
            {
                error = AppendClientPacket(*this,
                                           plan,
                                           targetId,
                                           protocol::map::BuildInventoryEndChangePacket(ownerId));
            }
        }

        if (error == WorldBackendSessionError::None)
        {
            error = AppendClientPacket(*this,
                                       plan,
                                       targetId,
                                       protocol::map::BuildKickEventPacket(
                                           targetId,
                                           kTradeExecuteCommandActorId,
                                           kTradeExecuteEventName,
                                           kTradeExecuteEventType,
                                           std::span<const std::uint8_t>(kickParams.data(), kickParams.size())));
        }
        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, message.sessionId);
        }
    }

    if (!tradeRelationManager_.Accept(relation->groupId))
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, message.sessionId);
    }

    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendGroupInviteResult(
    const bahamut::ipc::GroupInviteResult& message)
{
    std::uint32_t sessionId = message.sessionId;
    if (message.groupType == kLinkshellInviteRelationGroupType)
    {
        return BuildLinkshellInviteResultPlan(sessionId, message.result);
    }

    if (message.groupType == protocol::game::support::GROUP_TYPE_PARTY && message.result == 1)
    {
        const auto relation = partyManager_.GetInviteRelation(sessionId);
        // An already expired answer keeps the silent close below; only live accepts coordinate.
        if (relation && relation->inviteeActorId == sessionId && partyManager_.now_() < partyManager_.pendingPartyInvites_.at(sessionId).expiresAt)
        {
            WorldBackendSessionPlan plan;
            plan.sessionId = sessionId;
            WorldRecruitmentWork work;
            work.actorId                = sessionId;
            work.finalJoin              = true;
            work.partyInvite            = relation;
            const auto& pending         = partyManager_.pendingPartyInvites_.at(sessionId);
            work.partyInviterGeneration = pending.inviterGeneration;
            work.partyInviteExpires     = pending.expiresAt;
            plan.recruitmentWork        = std::move(work);
            return plan;
        }
    }

    WorldPartyResult partyResult =
        partyManager_.HandleInviteResult(sessionId, message.groupType, message.result);

    return BuildPartyBackendPlan(sessionId, partyResult);
}

WorldBackendSessionError WorldClientSessionRegistry::AppendPartyInviteRelationOffer(
    WorldBackendSessionPlan&        plan,
    const WorldPartyInviteRelation& relation) const
{
    const std::string inviterName = GetSessionName(relation.inviterActorId).value_or("");
    const std::string inviteeName = GetSessionName(relation.inviteeActorId).value_or("");

    // Both clients list the inviter first.
    for (std::uint32_t targetId : { relation.inviterActorId, relation.inviteeActorId })
    {
        const auto target = zoneSessions_.find(targetId);
        if (target == zoneSessions_.end())
        {
            continue;
        }

        WorldGroupRosterCache cache;
        cache.playerActorId       = targetId;
        cache.locationCode        = target->second.currentZoneId;
        cache.sequenceId          = 0;
        cache.group.groupId       = relation.groupId;
        cache.group.typeId        = kPartyInviteRelationGroupType;
        cache.group.localizedName = -1;
        cache.group.memberCount   = 2;
        cache.members             = {
            protocol::map::GroupMember{
                relation.inviterActorId, -1, 0, false, zoneSessions_.contains(relation.inviterActorId), inviterName },
            protocol::map::GroupMember{
                relation.inviteeActorId, -1, 0, false, zoneSessions_.contains(relation.inviteeActorId), inviteeName }
        };

        std::optional<std::vector<protocol::SubPacket>> roster =
            BuildWorldGroupRosterPackets(cache);
        if (!roster.has_value())
        {
            return WorldBackendSessionError::InvalidPacket;
        }

        for (protocol::SubPacket& packet : *roster)
        {
            plan.clientPacketSends.push_back(MakeClientPacketSend(targetId, std::move(packet)));
        }
    }

    if (zoneSessions_.contains(relation.inviteeActorId))
    {
        WorldBackendSessionError error = AppendClientPacket(*this,
                                                            plan,
                                                            relation.inviteeActorId,
                                                            BuildWorldGameMessageWithParams(kPartyInviteReceivedTextId, MakeStringParams(inviterName)));
        if (error != WorldBackendSessionError::None)
        {
            return error;
        }
    }

    if (zoneSessions_.contains(relation.inviterActorId))
    {
        return AppendClientPacket(*this,
                                  plan,
                                  relation.inviterActorId,
                                  BuildWorldGameMessageWithParams(kPartyInviteSentTextId, MakeStringParams(inviteeName)));
    }

    return WorldBackendSessionError::None;
}

WorldBackendSessionError WorldClientSessionRegistry::AppendPartyInviteRelationDelete(
    WorldBackendSessionPlan&        plan,
    const WorldPartyInviteRelation& relation) const
{
    for (std::uint32_t targetId : { relation.inviterActorId, relation.inviteeActorId })
    {
        if (!zoneSessions_.contains(targetId))
        {
            continue;
        }

        WorldBackendSessionError error = AppendClientPacket(*this,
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

WorldBackendSessionPlan WorldClientSessionRegistry::BuildPartyBackendPlan(
    std::uint32_t           sessionId,
    const WorldPartyResult& partyResult,
    RecruitmentTime         now)
{
    WorldBackendSessionPlan plan;
    plan.action                 = ToBackendSessionAction(partyResult.operation);
    plan.sessionId              = sessionId;
    const auto recruitmentError = AppendRecruitmentStateResets(plan, now);
    if (recruitmentError != WorldBackendSessionError::None)
    {
        return MakeBackendError(recruitmentError, sessionId);
    }

    // Expired relations close before any replacement offer reaches either client.
    for (const WorldPartyInviteRelation& relation : partyResult.expiredInviteRelations)
    {
        const auto error = AppendPartyInviteRelationDelete(plan, relation);
        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
    }

    if (!partyResult.Succeeded())
    {
        if (partyResult.error == WorldPartyError::InviteExpired ||
            (partyResult.error == WorldPartyError::MissingPendingInvite && !partyResult.expiredInviteRelations.empty()))
        {
            plan.action = WorldBackendSessionAction::PartyInviteResultHandled;
            return plan;
        }

        // A failed join consumes its relation and closes it on both clients.
        if (partyResult.inviteRelation.has_value())
        {
            for (std::uint32_t targetId : { partyResult.inviteRelation->inviterActorId,
                                            partyResult.inviteRelation->inviteeActorId })
            {
                if (!zoneSessions_.contains(targetId))
                {
                    continue;
                }
                const auto error = AppendClientPacket(*this, plan, targetId, BuildWorldGameMessage(partyResult.error == WorldPartyError::PartyFull ? kPartyJoinFullTextId : kPartyInviteUnavailableTextId));
                if (error != WorldBackendSessionError::None)
                {
                    return MakeBackendError(error, sessionId);
                }
            }
            const auto error = AppendPartyInviteRelationDelete(plan, *partyResult.inviteRelation);
            return error == WorldBackendSessionError::None ? plan : MakeBackendError(error, sessionId);
        }

        const bool isInvite           = partyResult.operation == WorldPartyOperation::PartyInviteByName ||
                                        partyResult.operation == WorldPartyOperation::PartyInviteByActorId;
        const bool unavailableInvitee = partyResult.error == WorldPartyError::PendingInvite ||
                                        partyResult.error == WorldPartyError::InvalidOperation ||
                                        partyResult.error == WorldPartyError::MissingSession;
        if (isInvite && (unavailableInvitee || partyResult.error == WorldPartyError::PartyFull) && zoneSessions_.contains(sessionId))
        {
            std::optional<protocol::SubPacket> message;
            if (partyResult.error == WorldPartyError::PartyFull)
            {
                message = BuildWorldGameMessage(kPartyInviteFullTextId);
            }
            else if (partyResult.error == WorldPartyError::PendingInvite)
            {
                message = BuildWorldGameMessage(kPartyInviteAnotherPendingTextId);
            }
            else
            {
                message = BuildWorldGameMessageWithParams(
                    kPartyInviteUnavailableTextId,
                    MakeStringParams(partyResult.targetName.empty()
                                         ? GetSessionName(partyResult.targetActorId).value_or("")
                                         : partyResult.targetName));
            }
            const auto error = AppendClientPacket(*this, plan, sessionId, std::move(message));
            return error == WorldBackendSessionError::None ? plan : MakeBackendError(error, sessionId);
        }

        return MakeBackendError(ToBackendSessionError(partyResult.error), sessionId);
    }

    auto appendPartyRoster =
        [this, &plan](const WorldPartySnapshot& party, std::uint32_t targetSessionId)
    {
        auto targetSession = zoneSessions_.find(targetSessionId);
        if (targetSession == zoneSessions_.end())
        {
            return WorldBackendSessionError::None;
        }

        WorldGroupRosterCache cache;
        cache.playerActorId       = targetSessionId;
        cache.locationCode        = targetSession->second.currentZoneId;
        cache.sequenceId          = 0;
        cache.group.groupId       = party.groupId;
        cache.group.typeId        = protocol::game::support::GROUP_TYPE_PARTY;
        cache.group.localizedName = -1;
        cache.group.memberCount =
            static_cast<std::uint32_t>(party.memberActorIds.size());
        cache.members.reserve(party.memberActorIds.size());

        cache.members.push_back(
            MakePartyMember(targetSessionId, GetSessionName(targetSessionId).value_or(""), true));
        for (std::uint32_t memberActorId : party.memberActorIds)
        {
            if (memberActorId == targetSessionId)
            {
                continue;
            }

            cache.members.push_back(
                MakePartyMember(memberActorId, GetSessionName(memberActorId).value_or(""), zoneSessions_.contains(memberActorId) || partyManager_.IsTrust(memberActorId)));
        }

        std::optional<std::vector<protocol::SubPacket>> roster =
            BuildWorldGroupRosterPackets(cache);
        if (!roster.has_value())
        {
            return WorldBackendSessionError::InvalidPacket;
        }

        const std::optional<std::uint32_t> selectedEntryToken =
            protocol::map::ReadGroupHeaderSelectedEntryToken((*roster)[0]);
        if (!selectedEntryToken.has_value() || *selectedEntryToken == 0)
        {
            return WorldBackendSessionError::InvalidPacket;
        }

        // Preserve the exact token serialized to this recipient. Chat echoes
        // this client-local value; it never derives one from a persistent ID.
        const std::optional<std::uint32_t> token = party.memberActorIds.size() > 1
                                                       ? selectedEntryToken
                                                       : std::nullopt;
        if (targetSession->second.partyGroupId != party.groupId ||
            targetSession->second.partyEntryToken != token)
        {
            ++targetSession->second.partyMembershipGeneration;
        }
        targetSession->second.partyGroupId    = party.groupId;
        targetSession->second.partyEntryToken = token;

        for (protocol::SubPacket& packet : *roster)
        {
            plan.clientPacketSends.push_back(MakeClientPacketSend(targetSessionId, std::move(packet)));
        }

        return WorldBackendSessionError::None;
    };

    auto appendPartyWork =
        [this, &plan](
            const WorldPartySnapshot& party,
            std::uint32_t             targetSessionId,
            std::string_view          targetName)
    {
        if (!zoneSessions_.contains(targetSessionId))
        {
            return WorldBackendSessionError::None;
        }

        std::vector<protocol::map::GroupWorkValue> values = {
            MakePartyOwnerWorkValue(party.leaderActorId)
        };
        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildSynchGroupWorkValuesPacket(
                targetSessionId,
                party.groupId,
                targetName,
                values);
        if (!packet.has_value())
        {
            return WorldBackendSessionError::InvalidPacket;
        }

        plan.clientPacketSends.push_back(MakeClientPacketSend(targetSessionId, std::move(*packet)));
        return WorldBackendSessionError::None;
    };

    auto appendLeaderToMembers =
        [&appendPartyWork](const WorldPartySnapshot& party)
    {
        for (std::uint32_t memberActorId : party.memberActorIds)
        {
            WorldBackendSessionError error = appendPartyWork(party, memberActorId, "partyGroupWork/leader");
            if (error != WorldBackendSessionError::None)
            {
                return error;
            }
        }
        return WorldBackendSessionError::None;
    };

    auto appendRosterToMembers =
        [&appendPartyRoster](const WorldPartySnapshot& party)
    {
        for (std::uint32_t memberActorId : party.memberActorIds)
        {
            WorldBackendSessionError error = appendPartyRoster(party, memberActorId);
            if (error != WorldBackendSessionError::None)
            {
                return error;
            }
        }

        return WorldBackendSessionError::None;
    };

    auto appendTextToMembers =
        [this, &plan](
            const WorldPartySnapshot&        party,
            std::uint16_t                    textId,
            const std::vector<std::uint8_t>& params)
    {
        for (std::uint32_t memberActorId : party.memberActorIds)
        {
            if (!zoneSessions_.contains(memberActorId))
            {
                continue;
            }
            WorldBackendSessionError error = AppendClientPacket(*this, plan, memberActorId, BuildWorldGameMessageWithParams(textId, params));
            if (error != WorldBackendSessionError::None)
            {
                return error;
            }
        }
        return WorldBackendSessionError::None;
    };

    // Each removal also leaves a solo party behind, so one snapshot means the
    // party had a single member and no text is due.
    const bool hadOtherMembers = partyResult.dirtyParties.size() > 1;

    for (const WorldPartySnapshot& party : partyResult.dirtyParties)
    {
        WorldBackendSessionError error = WorldBackendSessionError::None;
        switch (partyResult.operation)
        {
            case WorldPartyOperation::PartyInviteAccepted:
            {
                error             = appendRosterToMembers(party);
                const auto params = MakeStringParams(GetSessionName(partyResult.actorId).value_or(""));
                for (std::uint32_t memberActorId : party.memberActorIds)
                {
                    if (error == WorldBackendSessionError::None && zoneSessions_.contains(memberActorId))
                    {
                        error = AppendClientPacket(*this, plan, memberActorId, BuildWorldGameMessageWithParams(kPartyMemberJoinedTextId, params));
                    }
                }
                break;
            }
            case WorldPartyOperation::PartyLeaderPromoted:
                error = appendLeaderToMembers(party);
                if (error == WorldBackendSessionError::None)
                {
                    error = appendTextToMembers(party, kPartyLeaderChangedTextId, MakeStringParams(GetSessionName(partyResult.targetActorId).value_or("")));
                }
                break;
            case WorldPartyOperation::PartyMemberOusted:
                if (hadOtherMembers)
                {
                    const bool isOustedParty = party.memberActorIds.size() == 1 && party.memberActorIds[0] == partyResult.targetActorId;
                    error                    = isOustedParty
                                                   ? appendTextToMembers(party, kPartyYouOustedTextId, {})
                                                   : appendTextToMembers(party, kPartyMemberOustedTextId, MakeStringParams(GetSessionName(partyResult.targetActorId).value_or("")));
                }
                if (error == WorldBackendSessionError::None)
                {
                    error = appendRosterToMembers(party);
                }
                if (error == WorldBackendSessionError::None && party.memberActorIds.size() == 1 && party.memberActorIds[0] == partyResult.targetActorId)
                {
                    error = appendPartyWork(party, partyResult.targetActorId, "/_init");
                }
                else if (error == WorldBackendSessionError::None && partyResult.actorId == partyResult.targetActorId && party.leaderActorId != partyResult.actorId)
                {
                    // Only the leader can oust, so a self-oust passed leadership on.
                    error = appendLeaderToMembers(party);
                }
                break;
            case WorldPartyOperation::PartyLeft:
                // The remaining party comes first, then the leaver's new party.
                if (hadOtherMembers)
                {
                    error = appendTextToMembers(party, kPartyMemberLeftTextId, MakeStringParams(GetSessionName(partyResult.actorId).value_or("")));
                }
                if (error == WorldBackendSessionError::None)
                {
                    error = appendRosterToMembers(party);
                }
                if (error == WorldBackendSessionError::None && party.memberActorIds.size() == 1 && party.memberActorIds[0] == partyResult.actorId)
                {
                    error = appendPartyWork(party, partyResult.actorId, "/_init");
                }
                else if (error == WorldBackendSessionError::None && partyResult.targetActorId != 0 && party.leaderActorId == partyResult.targetActorId)
                {
                    // The leader left; remaining members learn the successor silently.
                    error = appendLeaderToMembers(party);
                }
                break;
            case WorldPartyOperation::PartyDisbanded:
                if (hadOtherMembers)
                {
                    error = appendTextToMembers(party, kPartyDisbandedTextId, {});
                }
                if (error == WorldBackendSessionError::None)
                {
                    error = appendRosterToMembers(party);
                }
                if (error == WorldBackendSessionError::None && party.memberActorIds.size() == 1)
                {
                    error = appendPartyWork(party, party.memberActorIds[0], "/_init");
                }
                break;
            case WorldPartyOperation::None:
                if (party.memberActorIds.size() > 1)
                {
                    // When live, replay the initiating member before the other peers.
                    error = appendPartyRoster(party, partyResult.actorId);
                    if (error == WorldBackendSessionError::None)
                    {
                        error = appendPartyWork(party, partyResult.actorId, "/_init");
                    }
                    for (std::uint32_t memberActorId : party.memberActorIds)
                    {
                        if (memberActorId == partyResult.actorId || error != WorldBackendSessionError::None)
                        {
                            continue;
                        }
                        error = appendPartyRoster(party, memberActorId);
                        if (error == WorldBackendSessionError::None)
                        {
                            error = appendPartyWork(party, memberActorId, "/_init");
                        }
                    }
                }
                else if (party.memberActorIds.size() == 1)
                {
                    // Singleton Login has no party roster or selected-group token.
                    auto target = zoneSessions_.find(party.memberActorIds[0]);
                    if (target != zoneSessions_.end())
                    {
                        if (target->second.partyGroupId != party.groupId || target->second.partyEntryToken.has_value())
                        {
                            ++target->second.partyMembershipGeneration;
                        }
                        target->second.partyGroupId = party.groupId;
                        target->second.partyEntryToken.reset();
                    }
                }
                break;
            case WorldPartyOperation::PartyInviteByName:
            case WorldPartyOperation::PartyInviteByActorId:
            case WorldPartyOperation::PartyInviteRejected:
                break;
        }

        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
    }

    if (partyResult.inviteRelation.has_value())
    {
        const WorldPartyInviteRelation& relation = *partyResult.inviteRelation;
        WorldBackendSessionError        error    = WorldBackendSessionError::None;
        switch (partyResult.operation)
        {
            case WorldPartyOperation::PartyInviteByName:
            case WorldPartyOperation::PartyInviteByActorId:
                error = AppendPartyInviteRelationOffer(plan, relation);
                break;
            case WorldPartyOperation::PartyInviteAccepted:
            {
                if (error == WorldBackendSessionError::None)
                {
                    error = AppendPartyInviteRelationDelete(plan, relation);
                }
                break;
            }
            case WorldPartyOperation::PartyInviteRejected:
                if (zoneSessions_.contains(relation.inviterActorId))
                {
                    error = AppendClientPacket(*this,
                                               plan,
                                               relation.inviterActorId,
                                               BuildWorldGameMessageWithParams(
                                                   kPartyInviteRefusedTextId,
                                                   MakeStringParams(GetSessionName(relation.inviteeActorId).value_or(""))));
                }
                if (error == WorldBackendSessionError::None)
                {
                    error = AppendPartyInviteRelationDelete(plan, relation);
                }
                break;
            default:
                break;
        }

        if (error != WorldBackendSessionError::None)
        {
            return MakeBackendError(error, sessionId);
        }
    }

    for (const WorldPartySnapshot& party : partyResult.dirtyParties)
    {
        std::vector<ZoneEndpoint> sentEndpoints;
        for (std::uint32_t memberActorId : party.memberActorIds)
        {
            auto session = zoneSessions_.find(memberActorId);
            if (session == zoneSessions_.end() || !session->second.currentRoute.has_value())
            {
                continue;
            }

            const ZoneEndpoint& endpoint = *session->second.currentRoute;
            if (std::find(sentEndpoints.begin(), sentEndpoints.end(), endpoint) != sentEndpoints.end())
            {
                continue;
            }

            bahamut::ipc::PartySync partySync;
            partySync.sessionId      = memberActorId;
            partySync.partyGroupId   = party.groupId;
            partySync.ownerActorId   = party.leaderActorId;
            partySync.memberActorIds = party.memberActorIds;

            plan.backendSends.push_back(BackendSend{ endpoint, std::move(partySync), session->second.attachmentScope });
            sentEndpoints.push_back(endpoint);
        }
    }

    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::BuildSelectedGroupChatPlan(
    std::uint32_t                                          sessionId,
    const protocol::world::SelectedGroupChatMessagePacket& packet) const
{
    const auto sender = zoneSessions_.find(sessionId);
    if (sender == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    const std::optional<WorldPartySnapshot> party =
        partyManager_.GetPartySnapshot(sessionId);
    const bool matchesParty =
        party.has_value() && sender->second.partyGroupId == party->groupId &&
        sender->second.partyEntryToken.has_value() &&
        packet.selectedGroupEntryToken == *sender->second.partyEntryToken;

    const std::optional<std::uint32_t> linkshellToken =
        GetPlayerLinkshellEntryToken(sessionId, sender->second.activeLinkshellGroupId);
    const bool matchesPlayerLinkshell =
        linkshellManager_ != nullptr && sender->second.activeLinkshellGroupId != 0 &&
        linkshellToken.has_value() && packet.selectedGroupEntryToken == *linkshellToken;

    if (matchesParty == matchesPlayerLinkshell)
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    std::vector<WorldSelectedGroupChatRecipient> recipients;
    WorldBackendSessionAction                    action = WorldBackendSessionAction::PartyChatRelayed;
    if (matchesPlayerLinkshell)
    {
        // The 1.23b client statically proves mode 5 selects the current type-20002
        // Group and emits 0x00C9 with its opaque entry token. Recipient and echo
        // behavior below follow the server's group-chat policy.
        // xivl-decomp:docs/net/wire-protocol.md, World Chat selected-group route
        const std::optional<WorldLinkshellSnapshot> linkshell =
            linkshellManager_->GetLinkshellByGroupId(sender->second.activeLinkshellGroupId);
        if (!linkshell.has_value() || !ContainsLinkshellMember(*linkshell, sessionId))
        {
            return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
        }

        for (const WorldLinkshellMember& member : linkshell->members)
        {
            // Sender echo is not included in linkshell delivery.
            if (member.characterId == sessionId)
            {
                continue;
            }

            const std::optional<std::uint32_t> recipientToken =
                GetPlayerLinkshellEntryToken(member.characterId, linkshell->groupId);
            const std::optional<std::uint64_t> membershipGeneration =
                GetPlayerLinkshellMembershipGeneration(
                    member.characterId,
                    linkshell->groupId);
            const WorldSession*                recipientSession = GetZoneSession(member.characterId);
            const std::optional<std::uint32_t> recipientSlot    = GetPlayerLinkshellSlot(member.characterId, linkshell->groupId);
            if (!recipientToken.has_value() || !membershipGeneration.has_value() ||
                recipientSession == nullptr || !recipientSession->currentRoute.has_value() || !recipientSlot.has_value())
            {
                continue;
            }

            recipients.push_back(
                { member.characterId,
                  *recipientToken,
                  linkshell->groupId,
                  WorldClientPacketSend::SelectedGroupAuthorization::Kind::PlayerLinkshell,
                  *membershipGeneration,
                  WorldClientChannel::Zone,
                  recipientSession->registrationGeneration,
                  recipientSlot,
                  recipientSession->attachmentScope });
        }
        action = WorldBackendSessionAction::PlayerLinkshellChatRelayed;
    }
    else
    {
        for (std::uint32_t memberActorId : party->memberActorIds)
        {
            // Sender echo is not included in party delivery.
            if (memberActorId == sessionId)
            {
                continue;
            }

            const auto recipient = zoneSessions_.find(memberActorId);
            if (recipient == zoneSessions_.end() ||
                recipient->second.partyGroupId != party->groupId ||
                !recipient->second.partyEntryToken.has_value())
            {
                continue;
            }

            recipients.push_back(
                { memberActorId,
                  *recipient->second.partyEntryToken,
                  party->groupId,
                  WorldClientPacketSend::SelectedGroupAuthorization::Kind::Party,
                  recipient->second.partyMembershipGeneration,
                  WorldClientChannel::Chat,
                  recipient->second.registrationGeneration,
                  std::nullopt,
                  recipient->second.attachmentScope });
        }
    }

    std::optional<std::vector<WorldClientPacketSend>> sends =
        BuildWorldSelectedGroupChatSends(
            GetSessionName(sessionId).value_or(""),
            packet.message,
            recipients,
            sessionId);
    if (!sends.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    WorldBackendSessionPlan plan;
    plan.action            = action;
    plan.sessionId         = sessionId;
    plan.clientPacketSends = std::move(*sends);
    return plan;
}

std::optional<std::uint32_t> WorldClientSessionRegistry::FindOnlineSessionByName(
    std::string_view name) const
{
    if (name.empty())
    {
        return std::nullopt;
    }

    if (std::optional<std::uint32_t> exact = partyManager_.FindSessionByName(name);
        exact.has_value() && zoneSessions_.contains(*exact))
    {
        return exact;
    }

    // Name lookup ignores case.
    for (const auto& entry : zoneSessions_)
    {
        const std::optional<std::string> sessionName = GetSessionName(entry.first);
        if (sessionName.has_value() && EqualsIgnoreAsciiCase(*sessionName, name))
        {
            return entry.first;
        }
    }

    return std::nullopt;
}

WorldBackendSessionPlan WorldClientSessionRegistry::BuildSocialPresencePlan(const bahamut::ipc::SocialPresenceRequest& message) const
{
    const WorldSession* session = GetZoneSession(message.sessionId);
    if (session == nullptr || !session->currentRoute.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, message.sessionId);
    }
    bahamut::ipc::SocialPresenceResult reply;
    reply.sessionId         = message.sessionId;
    reply.sessionGeneration = message.sessionGeneration;
    reply.requestId         = message.requestId;
    for (const std::uint32_t target : message.targetCharacterIds)
    {
        reply.online.push_back(target != 0 && zoneSessions_.contains(target) ? 1 : 0);
    }
    WorldBackendSessionPlan plan;
    plan.sessionId = message.sessionId;
    plan.backendSends.push_back({ *session->currentRoute, std::move(reply), session->attachmentScope });
    return plan;
}

bool WorldClientSessionRegistry::IsBlacklistedBy(
    std::uint32_t    ownerSessionId,
    std::string_view name,
    std::uint32_t    targetCharacterId) const
{
    if (!zoneSessions_.contains(ownerSessionId))
    {
        return true;
    }
    const social::LoadResult loaded = social::Load(ownerSessionId, false);
    if (!loaded.succeeded)
    {
        return true;
    }
    if (name.empty())
    {
        return false;
    }

    return std::any_of(
        loaded.entries.begin(),
        loaded.entries.end(),
        [name, targetCharacterId](const social::Entry& entry)
        {
            return targetCharacterId != 0 && entry.targetCharacterId.has_value()
                       ? *entry.targetCharacterId == targetCharacterId
                       : EqualsIgnoreAsciiCase(entry.name, name);
        });
}

// Recheck tell identity and blocking at the final delivery boundary.
bool WorldClientSessionRegistry::IsTellDeliveryAuthorized(const WorldClientPacketSend& send) const
{
    if (!send.tellAuthorization.has_value() || send.targetChannel != WorldClientChannel::Zone)
    {
        return false;
    }
    const auto&         auth      = *send.tellAuthorization;
    const WorldSession* sender    = GetZoneSession(auth.senderSessionId);
    const WorldSession* recipient = GetZoneSession(send.targetSessionId);
    return sender != nullptr && recipient != nullptr &&
           sender->registrationGeneration == auth.senderGeneration &&
           recipient->registrationGeneration == auth.recipientGeneration &&
           !IsBlacklistedBy(send.targetSessionId, GetSessionName(auth.senderSessionId).value_or(""), auth.senderSessionId);
}

WorldBackendSessionPlan WorldClientSessionRegistry::BuildTellPlan(
    std::uint32_t                             sessionId,
    const protocol::world::TellMessagePacket& packet) const
{
    if (!zoneSessions_.contains(sessionId))
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    const std::string                  senderName = GetSessionName(sessionId).value_or("");
    const std::optional<std::uint32_t> targetId   = FindOnlineSessionByName(packet.targetName);

    WorldBackendSessionPlan plan;
    plan.sessionId = sessionId;
    if (!targetId.has_value() || IsBlacklistedBy(*targetId, senderName, sessionId))
    {
        plan.action                    = WorldBackendSessionAction::TellRejected;
        WorldBackendSessionError error = AppendClientPacket(*this,
                                                            plan,
                                                            sessionId,
                                                            protocol::map::BuildSendMessagePacket(
                                                                sessionId,
                                                                protocol::map::kMessageTypeSystemError,
                                                                "",
                                                                kTellUndeliverableText));
        return error == WorldBackendSessionError::None ? plan : MakeBackendError(error, sessionId);
    }

    // The target sees the sender's actor id and name. Nothing echoes to the sender.
    plan.action                    = WorldBackendSessionAction::TellRelayed;
    WorldBackendSessionError error = AppendClientPacket(*this,
                                                        plan,
                                                        *targetId,
                                                        protocol::map::BuildSendMessagePacket(
                                                            sessionId,
                                                            protocol::map::kMessageTypeTell,
                                                            senderName,
                                                            packet.message));
    if (error == WorldBackendSessionError::None)
    {
        plan.clientPacketSends.back().tellAuthorization =
            WorldClientPacketSend::TellAuthorization{
                sessionId, zoneSessions_.at(sessionId).registrationGeneration, zoneSessions_.at(*targetId).registrationGeneration
            };
    }
    return error == WorldBackendSessionError::None ? plan : MakeBackendError(error, sessionId);
}

} // namespace bahamut::world
