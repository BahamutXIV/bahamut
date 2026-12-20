#include "ipc_server.h"
#include "ipc_server_internal.h"

#include "listener_handlers.h"
#include "log/log.h"
#include "protocol/game/c2s/0x01dd_player_search_request.h"

#include <algorithm>
#include <cassert>
#include <utility>
#include <vector>

namespace bahamut::world
{

void IpcServer::HandleMessage_PartyModify(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::PartyModify& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kPartyModifyName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendPartyModify(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kPartyModifyName, plan);
}

void IpcServer::HandleMessage_PartyLeave(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::PartyLeave& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kPartyLeaveName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendPartyLeave(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kPartyLeaveName, plan);
}

void IpcServer::HandleMessage_TrustAdd(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TrustAdd& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.leaderSessionId, mapIpp, bahamut::ipc::kTrustAddName))
    {
        return;
    }
    // The body carries no sessionId field, so the envelope check cannot bind it to the scope.
    if (dispatchScope_ == nullptr || dispatchScope_->sessionId != message.leaderSessionId)
    {
        ShowWarningFmt("ipc: {} names leader {} outside its session scope; dropping", bahamut::ipc::kTrustAddName, message.leaderSessionId);
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendTrustAdd(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kTrustAddName, plan);
}

void IpcServer::HandleMessage_TrustRemove(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TrustRemove& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.leaderSessionId, mapIpp, bahamut::ipc::kTrustRemoveName, true))
    {
        return;
    }
    if (dispatchScope_ == nullptr || dispatchScope_->sessionId != message.leaderSessionId)
    {
        ShowWarningFmt("ipc: {} names leader {} outside its session scope; dropping", bahamut::ipc::kTrustRemoveName, message.leaderSessionId);
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendTrustRemove(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kTrustRemoveName, plan);
}

void IpcServer::HandleMessage_PartyInvite(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::PartyInvite& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kPartyInviteName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendPartyInvite(message);
    if (plan.recruitmentWork)
    {
        QueueRecruitmentDecision(*plan.recruitmentWork);
        return;
    }
    ApplyWorldBackendSessionPlan(bahamut::ipc::kPartyInviteName, plan);
}

void IpcServer::HandleMessage_TradeOffer(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TradeOffer& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kTradeOfferName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendTradeOffer(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kTradeOfferName, plan);
}

void IpcServer::HandleMessage_TradeCancel(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TradeCancel& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kTradeCancelName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendTradeCancel(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kTradeCancelName, plan);
}

void IpcServer::HandleMessage_TradeAccept(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TradeAccept& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kTradeAcceptName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendTradeAccept(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kTradeAcceptName, plan);
}

void IpcServer::HandleMessage_GroupInviteResult(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::GroupInviteResult& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kGroupInviteResultName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendGroupInviteResult(message);
    if (plan.recruitmentWork)
    {
        QueueRecruitmentDecision(*plan.recruitmentWork);
        return;
    }
    ApplyWorldBackendSessionPlan(bahamut::ipc::kGroupInviteResultName, plan);
}

void IpcServer::HandleMessage_CreateLinkshell(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::CreateLinkshell& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kCreateLinkshellName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendCreateLinkshell(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kCreateLinkshellName, plan);
}

void IpcServer::HandleMessage_ModifyLinkshell(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::ModifyLinkshell& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kModifyLinkshellName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendModifyLinkshell(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kModifyLinkshellName, plan);
}

void IpcServer::HandleMessage_DeleteLinkshell(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::DeleteLinkshell& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kDeleteLinkshellName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendDeleteLinkshell(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kDeleteLinkshellName, plan);
}

void IpcServer::HandleMessage_LinkshellChange(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellChange& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kLinkshellChangeName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendLinkshellChange(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kLinkshellChangeName, plan);
}

void IpcServer::HandleMessage_LinkshellInvite(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellInvite& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kLinkshellInviteName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendLinkshellInvite(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kLinkshellInviteName, plan);
}

void IpcServer::HandleMessage_LinkshellInviteCancel(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellInviteCancel& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kLinkshellInviteCancelName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendLinkshellInviteCancel(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kLinkshellInviteCancelName, plan);
}

void IpcServer::HandleMessage_LinkshellLeave(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellLeave& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kLinkshellLeaveName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendLinkshellLeave(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kLinkshellLeaveName, plan);
}

void IpcServer::HandleMessage_LinkshellRankChange(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellRankChange& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kLinkshellRankChangeName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendLinkshellRankChange(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kLinkshellRankChangeName, plan);
}

void IpcServer::HandleMessage_PartySync(const bahamut::ipc::Ipp&, const bahamut::ipc::PartySync&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kPartySyncName);
}

void IpcServer::HandleMessage_TradeSync(const bahamut::ipc::Ipp&, const bahamut::ipc::TradeSync&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kTradeSyncName);
}

void IpcServer::HandleMessage_LinkshellResult(const bahamut::ipc::Ipp&, const bahamut::ipc::LinkshellResult&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kLinkshellResultName);
}

void IpcServer::HandleMessage_LinkshellPlate(const bahamut::ipc::Ipp&, const bahamut::ipc::LinkshellPlate&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kLinkshellPlateName);
}

void IpcServer::HandleMessage_ClientPacketRelay(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::ClientPacketRelay& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kClientPacketRelayName))
    {
        return;
    }
    const auto plan = context_->registry.ApplyBackendSocialQuery(message);
    if (plan.recruitmentWork)
    {
        QueueRecruitmentDecision(*plan.recruitmentWork);
        return;
    }
    ApplyWorldBackendSessionPlan(bahamut::ipc::kClientPacketRelayName, plan);
}

void IpcServer::HandleMessage_SocialPresenceRequest(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SocialPresenceRequest& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kSocialPresenceRequestName))
    {
        return;
    }
    if (!message.playerSearch)
    {
        ApplyWorldBackendSessionPlan(bahamut::ipc::kSocialPresenceRequestName, context_->registry.BuildSocialPresencePlan(message));
        return;
    }
    if (!protocol::map::ParsePlayerSearchFilters(message.searchFilters))
    {
        return;
    }
    const auto*         requester = context_->registry.GetZoneSession(message.sessionId);
    PendingPlayerSearch pending;
    pending.queryId                 = nextPlayerSearchQueryId_++;
    pending.worldGeneration         = requester->registrationGeneration;
    pending.scope                   = dispatchScope_ ? *dispatchScope_ : bahamut::ipc::IpcScope{};
    pending.startedMillis           = currentMillis_;
    pending.requester               = mapIpp;
    pending.reply.sessionId         = message.sessionId;
    pending.reply.sessionGeneration = message.sessionGeneration;
    pending.reply.requestId         = message.requestId;
    pending.reply.playerSearch      = true;
    std::vector<BackendSend> sends;
    for (const auto& server : context_->routeTable.ZoneServers())
    {
        const auto endpoint = ToIpp(server.Endpoint());
        if (!endpoint)
        {
            continue;
        }
        auto request               = message;
        request.targetCharacterIds = context_->registry.SessionIdsRoutedTo(server.Endpoint());
        // Retiring map owners stay routed for cleanup, but are no longer searchable.
        std::erase_if(request.targetCharacterIds, [&](std::uint32_t id)
                      {
                          return context_->registry.GetZoneSession(id) == nullptr;
                      });
        if (request.targetCharacterIds.empty())
        {
            continue;
        }
        request.requestId     = pending.queryId;
        request.requesterName = context_->registry.GetSessionName(message.sessionId).value_or("");
        for (const auto id : request.targetCharacterIds)
        {
            pending.candidateGenerations[id] = context_->registry.GetZoneSession(id)->registrationGeneration;
            pending.candidateScopes[id]      = context_->registry.CaptureIpcScope(id);
        }
        pending.waiting.insert(*endpoint);
        const auto scope = context_->registry.CaptureIpcPeerScope(server.Endpoint());
        pending.waitingScopes.emplace(*endpoint, scope);
        sends.push_back({ server.Endpoint(), bahamut::ipc::PlayerSearchPeerCollectRequest{ message.sessionId, pending.queryId, std::move(request.targetCharacterIds), message.searchFilters, request.requesterName }, scope });
    }
    playerSearches_.insert_or_assign(message.sessionId, std::move(pending));
    static_cast<void>(DispatchBackendSends(sends));
    if (sends.empty())
    {
        FinishPlayerSearch(message.sessionId, false);
    }
}

void IpcServer::HandleMessage_SocialPresenceResult(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SocialPresenceResult& message)
{
    assert(context_ != nullptr);
    const auto found = playerSearches_.find(message.sessionId);
    if (!message.playerSearch || found == playerSearches_.end())
    {
        return;
    }
    auto& pending = found->second;
    if (pending.scope.kind == bahamut::ipc::MessageScope::Session &&
        (!context_->registry.MatchesIpcScope(pending.scope) || !dispatchScope_ ||
         !pending.waitingScopes.contains(mapIpp) || pending.waitingScopes.at(mapIpp) != *dispatchScope_))
    {
        return;
    }
    if (message.requestId != pending.queryId || message.sessionGeneration != pending.reply.sessionGeneration ||
        !pending.waiting.erase(mapIpp))
    {
        return;
    }
    pending.reply.searchFailed = pending.reply.searchFailed || message.searchFailed;
    for (const auto& row : message.searchRows)
    {
        const auto  generation = pending.candidateGenerations.find(row.characterId);
        const auto* candidate  = context_->registry.GetZoneSession(row.characterId);
        const auto  owner      = ResolveExpectedMapSenderIpp(*context_, row.characterId, false);
        if (candidate && owner == mapIpp && generation != pending.candidateGenerations.end() &&
            candidate->registrationGeneration == generation->second &&
            (pending.scope.kind != bahamut::ipc::MessageScope::Session ||
             context_->registry.MatchesIpcScope(pending.candidateScopes.at(row.characterId))))
        {
            pending.reply.searchRows.push_back(row);
        }
    }
    if (pending.waiting.empty())
    {
        FinishPlayerSearch(message.sessionId, false);
    }
}

void IpcServer::HandleMessage_SocialBlacklistChanged(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SocialBlacklistChanged& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kSocialBlacklistChangedName))
    {
        return;
    }
    static_cast<void>(message);
}

void IpcServer::HandleMessage_RetainerRosterChanged(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::RetainerRosterChanged& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kRetainerRosterChangedName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendRetainerRosterChanged(message);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kRetainerRosterChangedName, plan);
}

} // namespace bahamut::world
