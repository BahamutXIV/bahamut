#include "ipc_server.h"
#include "ipc_server_internal.h"

#include "listener_handlers.h"
#include "log/log.h"
#include "zone/zone_record.h"

#include <algorithm>
#include <cassert>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::world
{

void IpcServer::ApplyWorldBackendSessionPlan(std::string_view messageType, const WorldBackendSessionPlan& plan)
{
    assert(context_ != nullptr);
    if (backendPlanObserver_)
    {
        backendPlanObserver_(plan);
    }

    if (!plan.Succeeded())
    {
        ShowErrorFmt(
            "ipc: {} processing failed: sessionId={} error={}",
            messageType,
            plan.sessionId,
            ToString(plan.error));
        if (!plan.backendSends.empty())
        {
            static_cast<void>(DispatchBackendSends(plan.backendSends));
        }
        return;
    }

    for (const WorldClientPacketSend& send : plan.clientPacketSends)
    {
        StashWorldClientPacketSendForDelivery(*context_, send);
    }

    ReleasePendingBackendResponseGateForWorldGroupInit(
        context_->pendingBackendResponses, plan.sessionId, plan.clientPacketSends);

    std::vector<BackendSend> sends;
    if (plan.backendSend.has_value())
    {
        sends.push_back(*plan.backendSend);
    }
    sends.insert(sends.end(), plan.backendSends.begin(), plan.backendSends.end());
    if (!sends.empty())
    {
        static_cast<void>(DispatchScopedBackendSends(*context_, sends));
        ReleasePendingBackendResponseGateForWorldGroupInit(
            context_->pendingBackendResponses, plan.sessionId, plan.clientPacketSends);
    }
}

void StashWorldClientPacketSendForDelivery(WorldIpcContext& context, const WorldClientPacketSend& send)
{
    if (!IsWorldClientPacketSendAuthorized(send, context.registry))
    {
        return;
    }
    std::optional<std::string> peerKey = ResolveZonePeerKeyForSession(context, send.targetSessionId);
    if (send.tellAuthorization.has_value() || send.selectedGroupAuthorization.has_value())
    {
        peerKey.reset();
        for (const auto& [key, channel] : context.peerChannels)
        {
            if (channel.ownedSessionId == send.targetSessionId && channel.channel == send.targetChannel && context.registry.IsCurrentPeer(channel))
            {
                peerKey = key;
                break;
            }
        }
    }
    if (!peerKey.has_value())
    {
        ShowWarningFmt(
            "ipc: no connected zone peer for session {}; dropping world-originated client send",
            send.targetSessionId);
        return;
    }

    protocol::SubPacket packet = send.packet;
    packet.header.targetId     = send.targetSessionId;

    auto existing = context.pendingBackendResponses.find(*peerKey);
    if (send.scope.kind == bahamut::ipc::MessageScope::Session && existing != context.pendingBackendResponses.end() &&
        existing->second.scope != send.scope)
    {
        context.pendingBackendResponses.erase(existing);
        existing = context.pendingBackendResponses.end();
    }
    if (existing != context.pendingBackendResponses.end())
    {
        if (PendingBackendResponseHeldBytes(existing->second) > context.pendingBackendResponseByteLimit)
        {
            DebugIpcFmt(
                "ipc: dropped world-originated client send for over-cap entry: sessionId={} peer={}",
                send.targetSessionId,
                *peerKey);
            return;
        }

        if (send.tellAuthorization.has_value() || send.selectedGroupAuthorization.has_value())
        {
            existing->second.authorizedClientSends.emplace(existing->second.backendClientSends.size(), send);
        }
        existing->second.backendClientSends.push_back(std::move(packet));
        return;
    }

    DeferredBackendClientResponse pending;
    pending.sessionId = send.targetSessionId;
    pending.scope     = send.scope;
    if (send.tellAuthorization.has_value() || send.selectedGroupAuthorization.has_value())
    {
        pending.authorizedClientSends.emplace(0, send);
    }
    pending.backendClientSends.push_back(std::move(packet));
    context.pendingBackendResponses.insert_or_assign(*peerKey, std::move(pending));
}

void IpcServer::HandleMessage_SessionBeginConfirm(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SessionBeginConfirm& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kSessionBeginConfirmName) ||
        !AuthorizeGrant(mapIpp, message.sessionId, message.admissionStatus, GrantStage::BeginConfirm))
    {
        return;
    }

    WorldBackendSessionPlan plan = dispatchScope_ ? context_->registry.ApplyScopedSessionBeginConfirm(*dispatchScope_, message)
                                                  : context_->registry.ApplyBackendSessionBeginConfirm(message);
    if (dispatchScope_ && plan.Succeeded())
    {
        const auto* session = context_->registry.GetZoneSession(message.sessionId);
        if (session && session->attachmentConfirmed && session->attachmentScope == *dispatchScope_)
        {
            ReleaseSessionAdmission(*context_, mapIpp, *dispatchScope_);
        }
        else if (!session)
        {
            // Drop closed candidate work before cleanup publishes.
            channel_.DiscardScope(mapIpp, *dispatchScope_);
            std::erase_if(heldRequests_, [&](const auto& held)
                          {
                              return held.peer == mapIpp && held.scope == *dispatchScope_;
                          });
            std::erase_if(context_->pendingBackendResponses, [&](const auto& row)
                          {
                              return row.second.scope == *dispatchScope_;
                          });
        }
    }
    ApplyWorldBackendSessionPlan(bahamut::ipc::kSessionBeginConfirmName, plan);
}

void IpcServer::HandleMessage_SessionEndConfirm(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SessionEndConfirm& message)
{
    assert(context_ != nullptr);
    if (dispatchScope_)
    {
        const auto* owner = context_->registry.GetIpcSessionOwner(*dispatchScope_, true);
        if (!owner || !owner->currentRoute || ToIpp(*owner->currentRoute) != mapIpp ||
            GrantFor(*owner, *owner->currentRoute) != message.admissionStatus)
        {
            return;
        }
    }
    else if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kSessionEndConfirmName, true) ||
             !AuthorizeGrant(mapIpp, message.sessionId, message.admissionStatus, GrantStage::EndConfirm))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendSessionEndConfirm(message, context_->routeTable);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kSessionEndConfirmName, plan);
}

void IpcServer::HandleMessage_WorldRequestZoneChange(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::WorldRequestZoneChange& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeGrant(mapIpp, message.sessionId, message.admissionStatus, GrantStage::Registered))
    {
        return;
    }
    bool exactReplay = false;
    if (const auto* session = context_->registry.GetZoneSession(message.sessionId);
        session && message.requestId.Valid() && message.worldRegistrationGeneration == session->registrationGeneration)
    {
        const auto matches = [&](const bahamut::ipc::WorldRequestZoneChange& request, const ZoneEndpoint& source)
        {
            return ToIpp(source) == mapIpp && bahamut::ipc::ToBytes(request) == bahamut::ipc::ToBytes(message);
        };
        if (session->zoneRequestSource)
        {
            exactReplay = (session->pendingZoneRequest && matches(*session->pendingZoneRequest, *session->zoneRequestSource)) ||
                          (session->arrivingZoneRequest && matches(*session->arrivingZoneRequest, *session->zoneRequestSource));
        }
        for (const auto& terminal : session->terminalZoneRequests)
        {
            exactReplay = exactReplay || matches(terminal.request, terminal.source);
        }
    }
    bool retiringSource = false;
    if (const auto* owner = context_->registry.GetRetiringMapOwner(message.sessionId);
        owner && message.requestId.Valid() && message.worldRegistrationGeneration == owner->registrationGeneration)
    {
        retiringSource     = owner->currentRoute && ToIpp(*owner->currentRoute) == mapIpp;
        const auto matches = [&](const auto& request, const ZoneEndpoint& source)
        {
            return ToIpp(source) == mapIpp && bahamut::ipc::ToBytes(request) == bahamut::ipc::ToBytes(message);
        };
        if (owner->zoneRequestSource)
        {
            retiringSource = retiringSource || (owner->pendingZoneRequest && matches(*owner->pendingZoneRequest, *owner->zoneRequestSource)) ||
                             (owner->arrivingZoneRequest && matches(*owner->arrivingZoneRequest, *owner->zoneRequestSource));
        }
        for (const auto& terminal : owner->terminalZoneRequests)
        {
            retiringSource = retiringSource || matches(terminal.request, terminal.source);
        }
    }
    // A former source may replay only the identical retained request, never install a new one.
    if (!exactReplay && !retiringSource && !AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kWorldRequestZoneChangeName))
    {
        return;
    }

    WorldBackendSessionPlan plan = context_->registry.ApplyBackendWorldRequestZoneChange(message, context_->routeTable);
    ApplyWorldBackendSessionPlan(bahamut::ipc::kWorldRequestZoneChangeName, plan);
}

void IpcServer::HandleMessage_ClientBoundPackets(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::ClientBoundPackets& message)
{
    assert(context_ != nullptr);
    if (!AuthorizeMapSource(*context_, message.sessionId, mapIpp, bahamut::ipc::kClientBoundPacketsName))
    {
        return;
    }

    std::optional<std::string> peerKey = ResolveZonePeerKeyForSession(*context_, message.sessionId);
    if (!peerKey.has_value())
    {
        DebugIpcFmt(
            "ipc: no connected zone peer for session {}; dropping client-bound burst",
            message.sessionId);
        return;
    }

    protocol::SubPacketStreamParseResult parsed = protocol::ParseSubPacketStream(message.stream);
    if (!parsed.Succeeded())
    {
        ShowErrorFmt(
            "ipc: client-bound burst parse failed for session {}: parseError={} bytesRead={}",
            message.sessionId,
            ToString(parsed.error),
            parsed.bytesRead);
        return;
    }

    auto existing = context_->pendingBackendResponses.find(*peerKey);
    if (dispatchScope_ && existing != context_->pendingBackendResponses.end() && existing->second.scope != *dispatchScope_)
    {
        return;
    }
    if (existing != context_->pendingBackendResponses.end())
    {
        DeferredBackendClientResponse& pending = existing->second;

        // Consume reply accounting even when an over-cap entry rejects the burst.
        if (PendingBackendResponseHeldBytes(pending) > context_->pendingBackendResponseByteLimit)
        {
            DebugIpcFmt(
                "ipc: dropped client-bound burst for over-cap entry: sessionId={} peer={} droppedPackets={}",
                message.sessionId,
                *peerKey,
                parsed.packets.size());
            if (!message.unsolicited && !DecrementPendingBurstReplies(pending))
            {
                ShowWarningFmt(
                    "ipc: pendingBurstReplies underflow on arrival: sessionId={} peer={}; flooring at zero",
                    message.sessionId,
                    *peerKey);
            }
            return;
        }

        // Suppress every group already known to be world-owned, including the active wait.
        std::vector<std::uint64_t> suppressGroupIds = pending.initializedWorldGroupIds;
        if (pending.waitForWorldGroupInit)
        {
            suppressGroupIds.push_back(pending.waitForWorldGroupInitGroupId);
        }

        const std::size_t removed = RemoveWorldPartyRosterPackets(parsed.packets, suppressGroupIds);
        if (removed != 0)
        {
            DebugIpcFmt(
                "ipc: suppressed world-owned party roster from arriving burst: sessionId={} suppressedPackets={}",
                message.sessionId,
                removed);
        }

        pending.backendClientSends.insert(
            pending.backendClientSends.end(),
            std::make_move_iterator(parsed.packets.begin()),
            std::make_move_iterator(parsed.packets.end()));

        if (!message.unsolicited && !DecrementPendingBurstReplies(pending))
        {
            ShowWarningFmt(
                "ipc: pendingBurstReplies underflow on arrival: sessionId={} peer={}; flooring at zero",
                message.sessionId,
                *peerKey);
        }
        return;
    }

    DeferredBackendClientResponse pending;
    pending.sessionId = message.sessionId;
    pending.scope     = dispatchScope_ ? *dispatchScope_ : bahamut::ipc::IpcScope{};
    if (dispatchScope_ && !message.unsolicited)
    {
        return;
    }
    pending.backendClientSends = std::move(parsed.packets);
    context_->pendingBackendResponses.insert_or_assign(*peerKey, std::move(pending));
}

} // namespace bahamut::world
