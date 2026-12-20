#include "ipc_server.h"
#include "ipc_server_internal.h"

#include "listener_handlers.h"
#include "log/log.h"
#include "world_peer.h"
#include "zone/zone_record.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::world
{
namespace
{

bool OwnsZoneRequestSource(const WorldClientSessionRegistry& registry, const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcScope& scope, const bahamut::ipc::WorldRequestZoneChange* request = nullptr)
{
    const auto matchesRequest = [&](const auto& retained)
    {
        return !request || (retained && bahamut::ipc::ToBytes(*retained) == bahamut::ipc::ToBytes(*request));
    };
    const auto matches = [&](const WorldSession* session)
    {
        return session &&
               ((session->zoneRequestSourceScope == scope && session->zoneRequestSource && ToIpp(*session->zoneRequestSource) == peer &&
                 (matchesRequest(session->pendingZoneRequest) || matchesRequest(session->arrivingZoneRequest))) ||
                std::any_of(session->terminalZoneRequests.begin(), session->terminalZoneRequests.end(), [&](const auto& terminal)
                            {
                                return terminal.scope == scope && ToIpp(terminal.source) == peer &&
                                       (!request || bahamut::ipc::ToBytes(terminal.request) == bahamut::ipc::ToBytes(*request));
                            }));
    };
    return matches(registry.GetZoneSession(scope.sessionId)) || matches(registry.GetRetiringMapOwner(scope.sessionId));
}

bool OwesClientReply(const BackendSend& send)
{
    if (send.scope.kind != bahamut::ipc::MessageScope::Session || send.suppressReply ||
        std::holds_alternative<bahamut::ipc::PartySync>(send.message) ||
        std::holds_alternative<bahamut::ipc::SessionLinkDead>(send.message))
    {
        return false;
    }
    const auto* error = std::get_if<bahamut::ipc::WorldError>(&send.message);
    return !error || !bahamut::ipc::HasAirshipTransferContext(error->airshipTransfer);
}

bool MatchesBodyScope(const bahamut::ipc::IpcScope& scope, const bahamut::ipc::AnyMessage& body)
{
    return std::visit([&]<typename Message>(const Message& message)
                      {
                          if (bahamut::ipc::ScopeOf(bahamut::ipc::kMessageTypeV<Message>) != scope.kind)
                          {
                              return false;
                          }
                          if (scope.kind == bahamut::ipc::MessageScope::Session)
                          {
                              if constexpr (requires { message.sessionId; })
                              {
                                  if (message.sessionId != scope.sessionId)
                                  {
                                      return false;
                                  }
                              }
                              if constexpr (requires { message.worldRegistrationGeneration; })
                              {
                                  if (message.worldRegistrationGeneration != scope.worldRegistrationGeneration)
                                  {
                                      return false;
                                  }
                              }
                          }
                          return true;
                      },
                      body);
}

} // namespace

IpcServer::IpcServer(bahamut::ipc::Channel channel, bahamut::crypto::IpcNonceGenerator nonces)
: channel_(channel)
, peers_(bahamut::ipc::IpcPeer::Role::World, channel, channel.ConfiguredPeers(), std::move(nonces))
{
}

bool IpcServer::BindAssociation(const bahamut::ipc::IpcPeer& peers, const bahamut::ipc::Ipp& peer)
{
    const auto current = peers.Current(peer);
    if (!current)
    {
        return false;
    }
    const auto found = associations_.find(peer);
    if (found != associations_.end())
    {
        return found->second == *current;
    }
    associations_.emplace(peer, *current);
    ShowInfoFmt("ipc: associated with map {}", peer.IpString());
    lastSeenMillis_.erase(peer);
    // A new association clears the dead marker, so it must also start the recovery retries.
    if (deadEndpoints_.erase(peer) != 0)
    {
        recoveringEndpoints_.insert(peer);
    }
    return true;
}

bool IpcServer::BindSession(const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcScope& scope)
{
    const auto found = associations_.find(peer);
    if (found == associations_.end() || found->second != scope.peerIncarnation ||
        scope.kind != bahamut::ipc::MessageScope::Session || scope.sessionId == 0 ||
        scope.worldRegistrationGeneration == 0 || scope.attachmentGeneration == 0)
    {
        return false;
    }
    if (const auto previous = sessionScopes_.find(scope.sessionId); previous != sessionScopes_.end() && previous->second.second != scope)
    {
        retiringSessionScopes_.push_back(previous->second);
    }
    sessionScopes_.insert_or_assign(scope.sessionId, std::pair{ peer, scope });
    return true;
}

bool IpcServer::ProcessValidatedEnvelope(WorldIpcContext& context, bahamut::ipc::IpcPeer& peers, const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope, std::uint64_t nowMillis, const EnvelopeDispatch& dispatch, bahamut::ipc::IncomingReservation reservation)
{
    peers.Tick(nowMillis);
    const auto association = associations_.find(peer);
    if (!dispatch || association == associations_.end() || association->second != envelope.scope.peerIncarnation ||
        !peers.IsCurrent(peer, envelope.scope.peerIncarnation))
    {
        return false;
    }
    const auto kind = std::visit([]<typename T>(const T&)
                                 {
                                     return bahamut::ipc::ScopeOf(bahamut::ipc::kMessageTypeV<T>);
                                 },
                                 envelope.message);
    if (kind != envelope.scope.kind || (kind != bahamut::ipc::MessageScope::Peer && kind != bahamut::ipc::MessageScope::Session))
    {
        return false;
    }
    if (kind == bahamut::ipc::MessageScope::Peer &&
        (envelope.scope.sessionId != 0 || envelope.scope.worldRegistrationGeneration != 0 || envelope.scope.attachmentGeneration != 0))
    {
        return false;
    }
    if (!MatchesBodyScope(envelope.scope, envelope.message))
    {
        return false;
    }
    if (kind == bahamut::ipc::MessageScope::Session)
    {
        const bool  endConfirm      = std::holds_alternative<bahamut::ipc::SessionEndConfirm>(envelope.message);
        const auto* request         = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&envelope.message);
        const auto  binding         = sessionScopes_.find(envelope.scope.sessionId);
        const bool  currentBinding  = binding != sessionScopes_.end() && binding->second.first == peer && binding->second.second == envelope.scope;
        const bool  retiringBinding = (endConfirm || request) && std::find(retiringSessionScopes_.begin(), retiringSessionScopes_.end(), std::pair{ peer, envelope.scope }) != retiringSessionScopes_.end();
        // A leader's trusts are removed while its session end is in flight.
        const bool  trustRemove   = std::holds_alternative<bahamut::ipc::TrustRemove>(envelope.message);
        const auto* session       = context.registry.GetIpcSessionOwner(envelope.scope, endConfirm || request || trustRemove);
        const bool  sourceRequest = request && OwnsZoneRequestSource(context.registry, peer, envelope.scope, request);
        if (!currentBinding && !retiringBinding && !sourceRequest)
        {
            return false;
        }
        if (!sourceRequest && (!session || !session->currentRoute || ToIpp(*session->currentRoute) != peer))
        {
            return false;
        }
    }

    struct ContextScope
    {
        IpcServer&                         server;
        WorldIpcContext*                   previous;
        const bahamut::ipc::IpcScope*      previousScope;
        bahamut::ipc::IncomingReservation* previousReservation;

        ~ContextScope()
        {
            server.context_             = previous;
            server.dispatchScope_       = previousScope;
            server.dispatchReservation_ = previousReservation;
        }
    } guard{ *this, context_, dispatchScope_, dispatchReservation_ };

    context_             = &context;
    dispatchScope_       = &envelope.scope;
    dispatchReservation_ = &reservation;
    currentMillis_       = nowMillis;
    SweepRecruitmentDecisions();
    const std::chrono::steady_clock::time_point now{ std::chrono::milliseconds(static_cast<std::chrono::milliseconds::rep>(nowMillis)) };
    static_cast<void>(DispatchScopedBackendSends(context, context.registry.ExpireAdmissionBarriers(now)));
    if (!dispatch(peer, envelope))
    {
        return false;
    }
    std::erase_if(retiringSessionScopes_, [&](const auto& binding)
                  {
                      return !context.registry.MatchesIpcScope(binding.second, true) &&
                             !OwnsZoneRequestSource(context.registry, binding.first, binding.second);
                  });
    std::erase_if(discardedSessionScopes_, [&](const auto& binding)
                  {
                      return !context.registry.MatchesIpcScope(binding.second, true);
                  });
    lastSeenMillis_[peer] = nowMillis;
    if (deadEndpoints_.erase(peer) != 0)
    {
        recoveringEndpoints_.insert(peer);
    }
    return true;
}

void IpcServer::CheckAssociationTimeouts(bahamut::ipc::IpcPeer& peers, std::uint64_t now)
{
    for (const auto& [peer, incarnation] : associations_)
    {
        const auto seen = lastSeenMillis_.find(peer);
        if (seen != lastSeenMillis_.end() && now >= seen->second && now - seen->second >= bahamut::ipc::PeerTimeoutMillis())
        {
            ShowWarningFmt("ipc: map {} silent for {} ms (limit {} ms); closing association", peer.IpString(), now - seen->second, bahamut::ipc::PeerTimeoutMillis());
            peers.Close(peer, incarnation, bahamut::ipc::IpcFaultReason::PeerUnavailable);
        }
    }
}

bool IpcServer::CloseAssociation(WorldIpcContext& context, bahamut::ipc::IpcPeer& peers, const bahamut::ipc::IpcFault& fault, const std::function<void(const std::string&)>& closePeer, const std::function<void(std::span<const BackendSend>)>& dispatch)
{
    const auto closure     = peers.Closure(fault.peer);
    const auto association = associations_.find(fault.peer);
    if (!closePeer || !dispatch || !closure || closure->peerIncarnation != fault.peerIncarnation ||
        association == associations_.end() || association->second != fault.peerIncarnation)
    {
        return false;
    }
    const auto route = std::find_if(context.routeTable.ZoneServers().begin(), context.routeTable.ZoneServers().end(), [&fault](const ZoneServer& server)
                                    {
                                        return ToIpp(server.Endpoint()) == fault.peer;
                                    });
    if (route == context.routeTable.ZoneServers().end())
    {
        return false;
    }
    // Close semantic admission before callbacks can reenter either owner.
    associations_.erase(association);
    context.registry.CloseIpcAssociation(route->Endpoint(), fault.peerIncarnation);
    {
        auto* previous = context_;
        context_       = &context;
        SweepRecruitmentDecisions();
        context_ = previous;
    }
    lastSeenMillis_.erase(fault.peer);
    identifiedEndpoints_.erase(fault.peer);
    recoveringEndpoints_.erase(fault.peer);
    deadEndpoints_.insert(fault.peer);
    std::vector<bahamut::ipc::IpcScope> captured;
    for (auto it = sessionScopes_.begin(); it != sessionScopes_.end();)
    {
        if (it->second.first == fault.peer && it->second.second.peerIncarnation == fault.peerIncarnation)
        {
            captured.push_back(it->second.second);
            it = sessionScopes_.erase(it);
        }
        else
        {
            ++it;
        }
    }
    std::erase_if(playerSearches_, [&fault](const auto& row)
                  {
                      return row.second.requester == fault.peer;
                  });
    std::erase_if(retiringSessionScopes_, [&fault](const auto& binding)
                  {
                      return binding.first == fault.peer && binding.second.peerIncarnation == fault.peerIncarnation;
                  });
    std::erase_if(heldRequests_, [&fault](const auto& held)
                  {
                      return held.peer == fault.peer && held.scope.peerIncarnation == fault.peerIncarnation;
                  });
    std::erase_if(discardedSessionScopes_, [&fault](const auto& binding)
                  {
                      return binding.first == fault.peer && binding.second.peerIncarnation == fault.peerIncarnation;
                  });
    for (const auto& scope : captured)
    {
        std::vector<std::string> keys;
        const auto               plan = CloseWorldIpcSession(scope, route->Endpoint(), context.registry, context.peerSessions, context.peerChannels, context.pendingBackendResponses, keys);
        dispatch(plan.backendSends);
        for (const auto& key : keys)
        {
            closePeer(key);
        }
    }
    const bool acknowledged = peers.AcknowledgeClosure(fault.peer, fault.peerIncarnation);
    if (acknowledged)
    {
        ShowInfoFmt("ipc: map {} closure acknowledged", fault.peer.IpString());
    }
    return acknowledged;
}

bool IpcServer::DispatchScopedEnvelope(const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope)
{
    return std::visit([&](const auto& message)
                      {
                          using T = std::decay_t<decltype(message)>;
                          if constexpr (std::is_same_v<T, bahamut::ipc::SessionBeginConfirm>)
                          {
                              HandleMessage_SessionBeginConfirm(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::SessionEndConfirm>)
                          {
                              HandleMessage_SessionEndConfirm(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::WorldRequestZoneChange>)
                          {
                              HandleMessage_WorldRequestZoneChange(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::PartyModify>)
                          {
                              HandleMessage_PartyModify(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::PartyLeave>)
                          {
                              HandleMessage_PartyLeave(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::TrustAdd>)
                          {
                              HandleMessage_TrustAdd(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::TrustRemove>)
                          {
                              HandleMessage_TrustRemove(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::PartyInvite>)
                          {
                              HandleMessage_PartyInvite(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::TradeOffer>)
                          {
                              HandleMessage_TradeOffer(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::TradeCancel>)
                          {
                              HandleMessage_TradeCancel(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::TradeAccept>)
                          {
                              HandleMessage_TradeAccept(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::GroupInviteResult>)
                          {
                              HandleMessage_GroupInviteResult(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::CreateLinkshell>)
                          {
                              HandleMessage_CreateLinkshell(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::ModifyLinkshell>)
                          {
                              HandleMessage_ModifyLinkshell(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::DeleteLinkshell>)
                          {
                              HandleMessage_DeleteLinkshell(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::LinkshellChange>)
                          {
                              HandleMessage_LinkshellChange(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::LinkshellInvite>)
                          {
                              HandleMessage_LinkshellInvite(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::LinkshellInviteCancel>)
                          {
                              HandleMessage_LinkshellInviteCancel(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::LinkshellLeave>)
                          {
                              HandleMessage_LinkshellLeave(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::LinkshellRankChange>)
                          {
                              HandleMessage_LinkshellRankChange(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::ClientBoundPackets>)
                          {
                              HandleMessage_ClientBoundPackets(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::Heartbeat>)
                          {
                              HandleMessage_Heartbeat(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::ClientPacketRelay>)
                          {
                              HandleMessage_ClientPacketRelay(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::SocialPresenceRequest>)
                          {
                              HandleMessage_SocialPresenceRequest(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::PlayerSearchPeerCollectResult>)
                          {
                              HandleMessage_PlayerSearchPeerCollectResult(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::RecruitmentStatusResult>)
                          {
                              return HandleRecruitmentStatusResult(peer, message);
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::SocialBlacklistChanged>)
                          {
                              HandleMessage_SocialBlacklistChanged(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::RetainerRosterChanged>)
                          {
                              HandleMessage_RetainerRosterChanged(peer, message);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::MapAdmissionChallenge>)
                          {
                              return HandleMessage_MapAdmissionChallenge(peer, message);
                          }
                          else if constexpr (std::is_same_v<T, bahamut::ipc::MapAdmissionState>)
                          {
                              HandleMessage_MapAdmissionState(peer, message);
                              return true;
                          }
                          else
                          {
                              return false;
                          }
                      },
                      envelope.message);
}

void IpcServer::PumpIncoming(WorldIpcContext& context, std::uint64_t nowMillis, const std::function<void(const std::string&)>& closePeer)
{
    currentMillis_ = nowMillis;
    peers_.Tick(nowMillis);
    const auto settle = [&]()
    {
        for (const auto& peer : channel_.ConfiguredPeers())
        {
            if (const auto fault = peers_.Closure(peer))
            {
                static_cast<void>(CloseAssociation(context, peers_, *fault, closePeer, [&](std::span<const BackendSend> sends)
                                                   {
                                                       static_cast<void>(DispatchScopedBackendSends(context, sends));
                                                   }));
            }
            if (BindAssociation(peers_, peer))
            {
                context.registry.BindIpcAssociation({ peer.IpString(), peer.Port() }, *peers_.Current(peer));
            }
        }
    };
    settle();
    bahamut::ipc::Ipp                 peer;
    bahamut::ipc::IpcEnvelope         envelope;
    bahamut::ipc::IncomingReservation reservation;
    for (std::size_t count = 0; count < bahamut::ipc::IpcTransport::kBatchOperations && channel_.TryReceive(peer, envelope, reservation); ++count)
    {
        if (envelope.scope.kind == bahamut::ipc::MessageScope::Bootstrap)
        {
            static_cast<void>(peers_.ProcessBootstrap(peer, envelope, nowMillis));
            settle();
            continue;
        }
        static_cast<void>(ProcessValidatedEnvelope(context, peers_, peer, envelope, nowMillis, [this](const auto& source, const auto& received)
                                                   {
                                                       return DispatchScopedEnvelope(source, received);
                                                   },
                                                   std::move(reservation)));
        peers_.Tick(nowMillis);
        settle();
    }
    TickScopedOwners(context, nowMillis);
    peers_.Tick(nowMillis);
    settle();
    static_cast<void>(TickPeerLiveness(nowMillis, {}));
    peers_.Tick(nowMillis);
    settle();
}

void IpcServer::Shutdown()
{
    // Maps fence their own holds when this World's heartbeats stop.
    stopping_ = true;
    recruitmentDecisions_.clear();
}

std::vector<bahamut::ipc::Ipp> IpcServer::TickPeerLiveness(std::uint64_t nowMillis, std::span<const bahamut::ipc::Ipp>, bahamut::ipc::IpcPeer* peers)
{
    // Judged after the drain so traffic queued during a stall counts first; a peer marked dead below must also lose its association.
    CheckAssociationTimeouts(peers ? *peers : peers_, nowMillis);
    if (!lastHeartbeatSentMillis_ || (nowMillis >= *lastHeartbeatSentMillis_ &&
                                      nowMillis - *lastHeartbeatSentMillis_ >= bahamut::ipc::kIpcHeartbeatIntervalMillis))
    {
        lastHeartbeatSentMillis_ = nowMillis;
        for (const auto& [peer, incarnation] : associations_)
        {
            if (lastSeenMillis_.contains(peer) &&
                channel_.Publish(peer, { { bahamut::ipc::MessageScope::Peer, 0, 0, 0, incarnation }, bahamut::ipc::Heartbeat{ worldIncarnation_ } }) == bahamut::ipc::PublicationResult::Queued)
            {
                identifiedEndpoints_.insert(peer);
            }
        }
    }
    std::vector<bahamut::ipc::Ipp> dead;
    for (auto seen = lastSeenMillis_.begin(); seen != lastSeenMillis_.end();)
    {
        if (nowMillis >= seen->second && nowMillis - seen->second >= bahamut::ipc::PeerTimeoutMillis())
        {
            dead.push_back(seen->first);
            deadEndpoints_.insert(seen->first);
            recoveringEndpoints_.erase(seen->first);
            seen = lastSeenMillis_.erase(seen);
        }
        else
        {
            ++seen;
        }
    }
    return dead;
}

std::size_t IpcServer::DispatchBackendSends(std::span<const BackendSend> sends)
{
    return context_ ? DispatchScopedBackendSends(*context_, sends) : 0;
}

bahamut::ipc::PublicationResult IpcServer::PublishBackendSend(WorldIpcContext& context, const BackendSend& send, std::optional<std::uint64_t> worldPartyGroupId, bool worldPartyGroupInitialized)
{
    using namespace bahamut::ipc;
    const auto target = ToIpp(send.target);
    if (!target || !MatchesBodyScope(send.scope, send.message))
    {
        return PublicationResult::Rejected;
    }
    const auto association = associations_.find(*target);
    if (association == associations_.end() || association->second != send.scope.peerIncarnation)
    {
        return PublicationResult::Rejected;
    }
    bool hold = false;
    if (send.scope.kind == MessageScope::Session)
    {
        const auto* session = context.registry.GetIpcSessionOwner(send.scope, true);
        if (!session)
        {
            session = context.registry.GetZoneSession(send.scope.sessionId);
        }
        const bool current      = session && session->currentRoute == send.target &&
                                  (context.registry.MatchesIpcScope(send.scope) ||
                                   (context.registry.MatchesIpcScope(send.scope, true) && std::holds_alternative<SessionEnd>(send.message)));
        const auto binding      = sessionScopes_.find(send.scope.sessionId);
        const bool captured     = (binding != sessionScopes_.end() && binding->second == std::pair{ *target, send.scope }) ||
                                  std::find(retiringSessionScopes_.begin(), retiringSessionScopes_.end(), std::pair{ *target, send.scope }) != retiringSessionScopes_.end();
        const bool sourceResult = std::holds_alternative<WorldError>(send.message) &&
                                  (OwnsZoneRequestSource(context.registry, *target, send.scope) || (!session && captured));
        if (!current && !sourceResult)
        {
            return PublicationResult::Rejected;
        }
        if (current && (std::holds_alternative<SessionBegin>(send.message) || std::holds_alternative<SessionEnd>(send.message)))
        {
            // A superseded owner's End retries beside its live replacement and must not take over the
            // replacement's binding; its confirmation is accepted as a retiring scope instead.
            const auto bound      = sessionScopes_.find(send.scope.sessionId);
            const bool supersedes = std::holds_alternative<SessionEnd>(send.message) && bound != sessionScopes_.end() &&
                                    context.registry.MatchesIpcScope(bound->second.second) &&
                                    !context.registry.MatchesIpcScope(send.scope);
            if (supersedes)
            {
                if (std::find(retiringSessionScopes_.begin(), retiringSessionScopes_.end(), std::pair{ *target, send.scope }) == retiringSessionScopes_.end())
                {
                    retiringSessionScopes_.emplace_back(*target, send.scope);
                }
            }
            else if (!BindSession(*target, send.scope))
            {
                return PublicationResult::Rejected;
            }
        }
        hold = current && !session->attachmentConfirmed && !std::holds_alternative<SessionBegin>(send.message) &&
               !std::holds_alternative<SessionEnd>(send.message) && !std::holds_alternative<SessionLinkDead>(send.message) &&
               !std::holds_alternative<WorldError>(send.message);
    }
    if (send.scope.kind == MessageScope::Session && worldIncarnation_.Valid() && !identifiedEndpoints_.contains(*target))
    {
        const auto identified = channel_.Publish(*target, { { MessageScope::Peer, 0, 0, 0, association->second }, Heartbeat{ worldIncarnation_ } });
        if (identified != PublicationResult::Queued)
        {
            return identified;
        }
        identifiedEndpoints_.insert(*target);
    }
    if (std::holds_alternative<SessionEnd>(send.message) &&
        std::find(discardedSessionScopes_.begin(), discardedSessionScopes_.end(), std::pair{ *target, send.scope }) == discardedSessionScopes_.end())
    {
        channel_.DiscardScope(*target, send.scope);
        discardedSessionScopes_.emplace_back(*target, send.scope);
        std::erase_if(heldRequests_, [&](const auto& held)
                      {
                          return held.peer == *target && held.scope == send.scope;
                      });
        std::erase_if(context.pendingBackendResponses, [&](const auto& row)
                      {
                          return row.second.scope == send.scope;
                      });
    }
    const auto result = channel_.Publish(*target, { send.scope, send.message }, hold);
    if (result == PublicationResult::HeldForAdmission)
    {
        const auto type = std::visit([]<typename T>(const T&)
                                     {
                                         return kMessageTypeV<T>;
                                     },
                                     send.message);
        heldRequests_.push_back({ *target, send.scope, type, OwesClientReply(send), worldPartyGroupId, worldPartyGroupInitialized });
    }
    if (result == PublicationResult::Queued && OwesClientReply(send) && context.registry.MatchesIpcScope(send.scope))
    {
        if (const auto peer = ResolveZonePeerKeyForSession(context, send.scope.sessionId))
        {
            RecordDispatchedBackendSends(context.pendingBackendResponses, *peer, send.scope.sessionId, 1, 1, worldPartyGroupId, worldPartyGroupInitialized, send.scope);
        }
    }
    return result;
}

std::size_t IpcServer::DispatchScopedBackendSends(WorldIpcContext& context, std::span<const BackendSend> sends, std::optional<std::uint64_t> worldPartyGroupId, bool worldPartyGroupInitialized)
{
    std::size_t count = 0;
    for (const auto& send : sends)
    {
        if (PublishBackendSend(context, send, worldPartyGroupId, worldPartyGroupInitialized) == bahamut::ipc::PublicationResult::Queued && OwesClientReply(send) &&
            context.registry.MatchesIpcScope(send.scope, true))
        {
            ++count;
        }
    }
    return count;
}

void IpcServer::TickScopedOwners(WorldIpcContext& context, std::uint64_t nowMillis)
{
    struct ContextScope
    {
        IpcServer&       server;
        WorldIpcContext* previous;

        ~ContextScope()
        {
            server.context_ = previous;
        }
    } guard{ *this, context_ };

    context_       = &context;
    currentMillis_ = nowMillis;
    SweepRecruitmentDecisions();
    std::vector<std::uint32_t> expired;
    for (const auto& [id, search] : playerSearches_)
    {
        if (nowMillis >= search.startedMillis && nowMillis - search.startedMillis >= protocol::game::support::kPlayerSearchTimeoutMillis)
        {
            expired.push_back(id);
        }
    }
    for (const auto id : expired)
    {
        FinishPlayerSearch(id, true);
    }
    const std::chrono::steady_clock::time_point now{ std::chrono::milliseconds(static_cast<std::chrono::milliseconds::rep>(nowMillis)) };
    static_cast<void>(DispatchScopedBackendSends(context, context.registry.ExpireAdmissionBarriers(now)));
    static_cast<void>(DispatchScopedBackendSends(context, context.registry.RetryAdmissionBarriers(now)));
    static_cast<void>(DispatchScopedBackendSends(context, context.registry.RetryInitialAirshipReload(context.routeTable, nowMillis)));
    for (auto endpoint = recoveringEndpoints_.begin(); endpoint != recoveringEndpoints_.end();)
    {
        const ZoneEndpoint route{ endpoint->IpString(), endpoint->Port() };
        static_cast<void>(DispatchScopedBackendSends(context, context.registry.RetryRetiringMapOwners(route, now)));
        const auto ids = context.registry.SessionIdsRoutedTo(route);
        if (std::any_of(ids.begin(), ids.end(), [&](std::uint32_t id)
                        {
                            return context.registry.GetRetiringMapOwner(id) != nullptr;
                        }))
        {
            ++endpoint;
        }
        else
        {
            endpoint = recoveringEndpoints_.erase(endpoint);
        }
    }
    for (const auto& route : context.registry.PeriodicRetryRoutes())
    {
        const auto peer = ToIpp(route);
        if (peer && !deadEndpoints_.contains(*peer))
        {
            static_cast<void>(DispatchScopedBackendSends(context, context.registry.RetryPeriodicRetiringMapOwners(route, now)));
        }
    }
}

bool IpcServer::AuthorizeGrant(const bahamut::ipc::Ipp& mapIpp, std::uint32_t sessionId, const bahamut::ipc::AdmissionStatus& admissionStatus, GrantStage stage) const
{
    const ZoneEndpoint endpoint{ mapIpp.IpString(), mapIpp.Port() };
    if (context_->registry.AuthorizeAdmissionTraffic(sessionId, endpoint, admissionStatus))
    {
        return true;
    }
    const auto expected = context_->registry.AdmissionStatusFor(sessionId, endpoint);
    if (stage == GrantStage::Registered || !expected.Valid() || !admissionStatus.Valid())
    {
        return false;
    }
    if (stage == GrantStage::EndConfirm)
    {
        return expected.mapRegistrationGeneration == 0 && expected == admissionStatus;
    }
    return expected.incarnation == admissionStatus.incarnation && expected.grant == admissionStatus.grant &&
           expected.worldRegistrationGeneration == admissionStatus.worldRegistrationGeneration;
}

void IpcServer::HandleMessage_Heartbeat(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::Heartbeat& message)
{
    if (context_)
    {
        static_cast<void>(DispatchBackendSends(context_->registry.ObserveMapIncarnation({ mapIpp.IpString(), mapIpp.Port() }, message.mapIncarnation)));
    }
}

void IpcServer::HandleMessage_EmptyStruct(const bahamut::ipc::Ipp&, const bahamut::ipc::EmptyStruct&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kEmptyStructName);
}

void IpcServer::HandleMessage_SessionBegin(const bahamut::ipc::Ipp&, const bahamut::ipc::SessionBegin&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kSessionBeginName);
}

void IpcServer::HandleMessage_SessionEnd(const bahamut::ipc::Ipp&, const bahamut::ipc::SessionEnd&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kSessionEndName);
}

void IpcServer::HandleMessage_MapDrainPendingSends(const bahamut::ipc::Ipp&, const bahamut::ipc::MapDrainPendingSends&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kMapDrainPendingSendsName);
}

void IpcServer::HandleMessage_WorldError(const bahamut::ipc::Ipp&, const bahamut::ipc::WorldError&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kWorldErrorName);
}

void IpcServer::HandleMessage_SessionLinkDead(const bahamut::ipc::Ipp&, const bahamut::ipc::SessionLinkDead&)
{
    ShowWarningFmt("ipc: world received unexpected message type {}; dropping", bahamut::ipc::kSessionLinkDeadName);
}

void IpcServer::HandleUnknownMessage(const bahamut::ipc::Ipp&, std::span<const std::uint8_t> message)
{
    ShowWarningFmt("ipc: world received an unrecognized message type; dropping ({} bytes)", message.size());
}

} // namespace bahamut::world
