#include "ipc_client.h"

#include "client_send_assembly.h"
#include "cpp_module.h"
#include "log/log.h"
#include "map_diagnostics.h"
#include "map_runtime.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "map_runtime_social.h"
#include "service/ipc_endpoint.h"

#include <algorithm>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bahamut::map
{
namespace
{

// Bootstrap replaces this initial log label with the configured association.
[[nodiscard]] bahamut::ipc::Ipp resolveWorldLogIpp()
{
    const std::optional<bahamut::common::IpcEndpointConfig> config =
        bahamut::common::ReadIpcEndpointConfig();
    if (!config.has_value())
    {
        return bahamut::ipc::Ipp();
    }

    return bahamut::ipc::Ipp(bahamut::ipc::ParseIp(config->ip).value_or(0), config->port);
}

// Diagnostic-only stand-in for PacketOpcodes: backendSends are typed ipc
// structs rather than SubPackets with a wire opcode, so this names the message
// types instead of listing numeric opcodes.
[[nodiscard]] std::string backendMessageNamesSummary(
    const std::vector<bahamut::ipc::AnyMessage>& messages)
{
    if (messages.empty())
    {
        return "none";
    }

    std::ostringstream output;
    for (std::size_t index = 0; index < messages.size(); ++index)
    {
        if (index != 0)
        {
            output << ',';
        }
        output << bahamut::ipc::ToString(messages[index]);
    }

    return output.str();
}

// True only when every event in a non-empty batch is a position sample,
// applied or dropped as stale: the common per-tick case (client walking
// around) that would otherwise spam one info line per poll with nothing new.
[[nodiscard]] bool isMovementOnlyEventBatch(std::span<const MapPacketProcessorEvent> events)
{
    if (events.empty())
    {
        return false;
    }

    for (const MapPacketProcessorEvent& event : events)
    {
        if (event.action != MapSessionAction::PositionUpdated &&
            event.action != MapSessionAction::PositionRejected)
        {
            return false;
        }
    }

    return true;
}

// A granted session's lifecycle message leaves only while its grant is current
// and the Map still owns its database writer. Reading the cached writer state
// never touches the database. A message without a grant is not gated.
// A confirm for a superseded registration carries a grant its replacement has ended.
[[nodiscard]] bool egressAllowed(const MapRuntime& runtime, const bahamut::ipc::AnyMessage& message, bool grantEnded = false)
{
    return std::visit([&](const auto& value)
                      {
                          if constexpr (requires { value.admissionStatus; value.sessionId; })
                          {
                              return (grantEnded || runtime.AuthorizeAdmissionTraffic(value.sessionId, value.admissionStatus)) &&
                                     (!value.admissionStatus.Valid() || runtime.AdmissionWriterOwned());
                          }
                          else
                          {
                              return true;
                          }
                      },
                      message);
}

} // namespace

IpcClient::IpcClient(
    MapRuntime&                        runtime,
    bahamut::ipc::Channel              channel,
    bahamut::crypto::IpcNonceGenerator nonces)
: runtime_(runtime)
, channel_(channel)
, peers_(bahamut::ipc::IpcPeer::Role::Map, channel, channel.ConfiguredPeers(), std::move(nonces))
, worldIpp_(resolveWorldLogIpp())
{
}

bool IpcClient::BindAssociation(const bahamut::ipc::IpcPeer& peers, const bahamut::ipc::Ipp& peer)
{
    const auto current = peers.Current(peer);
    if (!current || retiringAssociation_)
    {
        return false;
    }
    if (association_)
    {
        return worldIpp_ == peer && association_ == current;
    }
    association_            = *current;
    gameplayPaused_         = false;
    completedRecruitmentId_ = 0;
    worldIpp_               = peer;
    lastWorldMessageMillis_.reset();
    ShowInfoFmt("ipc: associated with world {}", peer.IpString());
    return true;
}

bool IpcClient::BindSession(const bahamut::ipc::IpcScope& scope)
{
    auto* session = runtime_.Sessions().GetSession(scope.sessionId);
    if (!association_ || retiringAssociation_ || scope.peerIncarnation != *association_ ||
        scope.kind != bahamut::ipc::MessageScope::Session || scope.attachmentGeneration == 0 ||
        scope.worldRegistrationGeneration == 0 || !session || session->worldRegistrationGeneration != scope.worldRegistrationGeneration)
    {
        return false;
    }
    const auto previous = sessionHighWater_.find(scope.sessionId);
    if (previous != sessionHighWater_.end() &&
        (scope.worldRegistrationGeneration < previous->second.worldRegistrationGeneration ||
         (scope.worldRegistrationGeneration == previous->second.worldRegistrationGeneration && scope.attachmentGeneration < previous->second.attachmentGeneration)))
    {
        return false;
    }
    bahamut::ipc::SessionEnd end;
    end.sessionId                   = scope.sessionId;
    end.worldRegistrationGeneration = scope.worldRegistrationGeneration;
    end.admissionStatus             = session->admissionStatus;
    if (session->airshipTravel)
    {
        end.airshipTransfer = session->airshipTravel->context;
    }
    session->ipcScope = scope;
    sessionHighWater_.insert_or_assign(scope.sessionId, scope);
    sessionScopes_.insert_or_assign(scope.sessionId, SessionBinding{ scope, end, {} });
    return true;
}

bool IpcClient::GameplayHeld() const noexcept
{
    return gameplayPaused_ || recruitmentResuming_ ||
           (recruitmentResult_ && recruitmentResult_->status == bahamut::ipc::kRecruitmentStatusHeld);
}

void IpcClient::PauseGameplay()
{
    if (association_)
    {
        channel_.Close(worldIpp_, *association_, bahamut::ipc::IpcFaultReason::OwnerClosed);
    }
    gameplayPaused_ = true;
    recruitmentCommand_.reset();
    recruitmentResult_.reset();
    recruitmentResuming_ = false;
    deferredState_.clear();
    deferredGameplay_.clear();
}

bool IpcClient::PollsHeld() const noexcept
{
    return recruitmentResuming_ ||
           (recruitmentResult_ && recruitmentResult_->status == bahamut::ipc::kRecruitmentStatusHeld);
}

bool IpcClient::GameplayResuming() const noexcept
{
    return recruitmentResuming_ && !gameplayPaused_;
}

bool IpcClient::SettleGameplayFault()
{
    if (dispatchPeers_)
    {
        dispatchPeers_->Tick(dispatchNowMillis_);
        if (const auto fault = dispatchPeers_->Closure(worldIpp_))
        {
            static_cast<void>(CloseAssociation(*dispatchPeers_, *fault));
        }
    }
    return gameplayPaused_;
}

void IpcClient::HandleRecruitmentStatus(const bahamut::ipc::RecruitmentStatusCommand& command)
{
    using namespace bahamut::ipc;
    auto reply = RecruitmentStatusResult{ command.operationId, command.stage, command.listingKey, command.targetRoles, command.poster, command.applicant, kRecruitmentStatusUnavailable };
    if (gameplayPaused_)
    {
        return;
    }
    auto acquire  = command;
    acquire.phase = kRecruitmentStatusAcquire;
    if (command.phase == kRecruitmentStatusRelease)
    {
        if (recruitmentCommand_ && recruitmentCommand_->operationId == command.operationId)
        {
            if (*recruitmentCommand_ != acquire)
            {
                return;
            }
            recruitmentResuming_ = true;
            return;
        }
        completedRecruitmentId_ = std::max(completedRecruitmentId_, command.operationId);
        reply.status            = kRecruitmentStatusReleased;
        if (!recruitmentCommand_ && command.operationId == completedRecruitmentId_)
        {
            recruitmentCommand_  = acquire;
            recruitmentResult_   = reply;
            recruitmentResuming_ = true;
            return;
        }
        SendBackendMessage(reply);
        return;
    }
    if (command.operationId <= completedRecruitmentId_)
    {
        SendBackendMessage(reply);
        return;
    }
    if (recruitmentCommand_)
    {
        if (*recruitmentCommand_ == command && !recruitmentResuming_)
        {
            SendBackendMessage(*recruitmentResult_);
        }
        else
        {
            SendBackendMessage(reply);
        }
        return;
    }
    const auto localGeneration = [&](const RecruitmentStatusBinding& actor) -> std::uint64_t
    {
        const auto  binding = sessionScopes_.find(actor.sessionId);
        const auto* session = runtime_.Sessions().GetSession(actor.sessionId);
        if (!session || !session->character || session->registrationGeneration == 0 ||
            binding == sessionScopes_.end() || !binding->second.active ||
            binding->second.scope.peerIncarnation != *association_ ||
            binding->second.scope.worldRegistrationGeneration != actor.worldRegistrationGeneration ||
            binding->second.scope.attachmentGeneration != actor.attachmentGeneration ||
            session->worldRegistrationGeneration != actor.worldRegistrationGeneration ||
            session->ipcScope != binding->second.scope)
        {
            return 0;
        }
        return session->registrationGeneration;
    };
    const bool poster              = (command.targetRoles & kRecruitmentStatusPoster) != 0;
    const bool applicant           = (command.targetRoles & kRecruitmentStatusApplicant) != 0;
    const auto posterGeneration    = poster ? localGeneration(command.poster) : 0;
    const auto applicantGeneration = applicant ? localGeneration(command.applicant) : 0;
    if ((!poster || posterGeneration != 0) && (!applicant || applicantGeneration != 0))
    {
        reply.posterLocalGeneration    = posterGeneration;
        reply.applicantLocalGeneration = applicantGeneration;
        if (poster && IsRecruitmentContentRestricted(runtime_.Sessions(), command.poster.sessionId))
        {
            reply.restrictedRoles |= kRecruitmentStatusPoster;
        }
        if (applicant && IsRecruitmentContentRestricted(runtime_.Sessions(), command.applicant.sessionId))
        {
            reply.restrictedRoles |= kRecruitmentStatusApplicant;
        }
        reply.status = reply.restrictedRoles ? kRecruitmentStatusRestricted : kRecruitmentStatusHeld;
    }
    recruitmentCommand_ = command;
    recruitmentResult_  = reply;
    SendBackendMessage(reply);
}

bool IpcClient::DeferRuntimeEnvelope(const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope, bahamut::ipc::IncomingReservation& reservation)
{
    using namespace bahamut::ipc;
    const bool gameplay = std::holds_alternative<ClientPacketRelay>(envelope.message) ||
                          std::holds_alternative<MapDrainPendingSends>(envelope.message);
    const bool state    = std::holds_alternative<SessionBegin>(envelope.message) ||
                          std::holds_alternative<SessionEnd>(envelope.message) ||
                          std::holds_alternative<SessionLinkDead>(envelope.message) ||
                          std::holds_alternative<PartySync>(envelope.message) ||
                          std::holds_alternative<TradeSync>(envelope.message) ||
                          std::holds_alternative<WorldError>(envelope.message) ||
                          std::holds_alternative<LinkshellResult>(envelope.message) ||
                          std::holds_alternative<LinkshellPlate>(envelope.message) ||
                          std::holds_alternative<SocialPresenceResult>(envelope.message);
    if ((!GameplayHeld() && deferredGameplay_.empty()) || (!gameplay && !state))
    {
        return false;
    }
    // State runs immediately outside a hold, ahead of any retained gameplay.
    if (!GameplayHeld() && state)
    {
        return false;
    }
    std::uint64_t generation = 0;
    if (gameplay)
    {
        const auto* session = runtime_.Sessions().GetSession(envelope.scope.sessionId);
        if (!session || CaptureMapSessionScope(runtime_.Sessions(), envelope.scope.sessionId) != envelope.scope)
        {
            return true;
        }
        generation = session->registrationGeneration;
    }
    if (!reservation)
    {
        channel_.Close(peer, envelope.scope.peerIncarnation, IpcFaultReason::QueueLimitExceeded);
        PauseGameplay();
        return true;
    }
    try
    {
        (state ? deferredState_ : deferredGameplay_).push_back({ peer, envelope, generation, std::move(reservation) });
    }
    catch (const std::bad_alloc&)
    {
        channel_.Close(peer, envelope.scope.peerIncarnation, IpcFaultReason::AllocationFailure);
        PauseGameplay();
    }
    return true;
}

bool IpcClient::ReplayDeferred(bool state)
{
    if (SettleGameplayFault())
    {
        return false;
    }
    auto& queue = state ? deferredState_ : deferredGameplay_;
    if (queue.empty() || gameplayPaused_ || !dispatchPeers_)
    {
        return false;
    }
    auto retained = std::move(queue.front());
    queue.pop_front();
    const auto* session = runtime_.Sessions().GetSession(retained.envelope.scope.sessionId);
    if (!state && (!session || session->registrationGeneration != retained.localGeneration))
    {
        return true;
    }
    replayingDeferred_ = true;
    static_cast<void>(ProcessValidatedEnvelope(*dispatchPeers_, retained.peer, retained.envelope, dispatchNowMillis_, [this](const auto& source, const auto& envelope)
                                               {
                                                   return DispatchScopedEnvelope(source, envelope);
                                               },
                                               std::move(retained.reservation)));
    replayingDeferred_ = false;
    return true;
}

void IpcClient::ResumeGameplayTurn(const std::function<void()>& polls)
{
    if (!recruitmentResuming_ || SettleGameplayFault())
    {
        return;
    }
    for (std::size_t count = 0; count < bahamut::ipc::IpcTransport::kBatchOperations && ReplayDeferred(true); ++count)
    {
    }
    if (!deferredState_.empty() || SettleGameplayFault())
    {
        return;
    }
    static_cast<void>(ReplayDeferred(false));
    if (SettleGameplayFault())
    {
        return;
    }
    replayingDeferred_ = true;
    polls();
    replayingDeferred_ = false;
    if (SettleGameplayFault())
    {
        return;
    }
    auto reply                     = *recruitmentResult_;
    reply.status                   = bahamut::ipc::kRecruitmentStatusReleased;
    reply.restrictedRoles          = 0;
    reply.posterLocalGeneration    = 0;
    reply.applicantLocalGeneration = 0;
    if (!association_ || retiringAssociation_ ||
        channel_.Publish(worldIpp_, { { bahamut::ipc::MessageScope::Peer, 0, 0, 0, *association_ }, reply }) != bahamut::ipc::PublicationResult::Queued)
    {
        PauseGameplay();
        return;
    }
    completedRecruitmentId_ = std::max(completedRecruitmentId_, reply.operationId);
    recruitmentCommand_.reset();
    recruitmentResult_.reset();
    recruitmentResuming_ = false;
}

bool IpcClient::ProcessValidatedEnvelope(bahamut::ipc::IpcPeer& peers, const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope, std::uint64_t nowMillis, const EnvelopeDispatch& dispatch, bahamut::ipc::IncomingReservation reservation)
{
    peers.Tick(nowMillis);
    if (!dispatch || !association_ || retiringAssociation_ || gameplayPaused_ || peer != worldIpp_ ||
        *association_ != envelope.scope.peerIncarnation || !peers.IsCurrent(peer, envelope.scope.peerIncarnation))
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
    dispatchPeers_     = &peers;
    dispatchNowMillis_ = nowMillis;
    if (kind == bahamut::ipc::MessageScope::Session)
    {
        const bool identityMatches = std::visit([&](const auto& message)
                                                {
                                                    if constexpr (requires { message.sessionId; })
                                                    {
                                                        if (message.sessionId != envelope.scope.sessionId)
                                                        {
                                                            return false;
                                                        }
                                                    }
                                                    if constexpr (requires { message.worldRegistrationGeneration; })
                                                    {
                                                        if (message.worldRegistrationGeneration != envelope.scope.worldRegistrationGeneration)
                                                        {
                                                            return false;
                                                        }
                                                    }
                                                    return true;
                                                },
                                                envelope.message);
        if (!identityMatches || envelope.scope.sessionId == 0 || envelope.scope.worldRegistrationGeneration == 0 || envelope.scope.attachmentGeneration == 0)
        {
            return false;
        }
        if (!replayingDeferred_ && DeferRuntimeEnvelope(peer, envelope, reservation))
        {
            return true;
        }
        auto        binding     = sessionScopes_.find(envelope.scope.sessionId);
        const auto* end         = std::get_if<bahamut::ipc::SessionEnd>(&envelope.message);
        const auto  pendingEnd  = end ? std::find_if(retainedSessionEnds_.begin(), retainedSessionEnds_.end(), [&](const auto& pending)
                                                     {
                                                       return pending.scope == envelope.scope;
                                                     })
                                      : retainedSessionEnds_.end();
        const bool  retainedEnd = end && pendingEnd != retainedSessionEnds_.end();
        // An End for an older registration than the live one holds no writer here; the runtime
        // answers it without touching the live session or its binding.
        const auto* liveSession = end && !retainedEnd ? runtime_.Sessions().GetSession(envelope.scope.sessionId) : nullptr;
        const bool  olderEnd    = liveSession && liveSession->ipcScope != envelope.scope &&
                                  liveSession->worldRegistrationGeneration > envelope.scope.worldRegistrationGeneration;
        const bool  exactEnd    = retainedEnd || olderEnd;
        if (retainedEnd)
        {
            const auto* live = runtime_.Sessions().GetSession(envelope.scope.sessionId);
            if (bahamut::ipc::ToBytes(*end) != bahamut::ipc::ToBytes(pendingEnd->message) ||
                (live && live->ipcScope != envelope.scope && live->worldRegistrationGeneration <= envelope.scope.worldRegistrationGeneration))
            {
                return false;
            }
        }
        const auto* result         = std::get_if<bahamut::ipc::WorldError>(&envelope.message);
        const bool  retainedResult = result && runtime_.Movement().CaptureZoneRequestResultScope(*result) == envelope.scope;
        if (std::holds_alternative<bahamut::ipc::SessionBegin>(envelope.message))
        {
            const auto highWater = sessionHighWater_.find(envelope.scope.sessionId);
            if (highWater != sessionHighWater_.end())
            {
                const auto& previous = highWater->second;
                const bool  newer    = envelope.scope.worldRegistrationGeneration > previous.worldRegistrationGeneration ||
                                       (envelope.scope.worldRegistrationGeneration == previous.worldRegistrationGeneration &&
                                        envelope.scope.attachmentGeneration > previous.attachmentGeneration);
                if (!newer && (previous != envelope.scope ||
                               (binding != sessionScopes_.end() && (binding->second.scope != envelope.scope || !binding->second.active))))
                {
                    const auto&                    begin   = std::get<bahamut::ipc::SessionBegin>(envelope.message);
                    const bahamut::ipc::AnyMessage failure = bahamut::ipc::SessionBeginConfirm{
                        begin.sessionId, static_cast<std::uint16_t>(MapRuntimeError::PacketProcessorFailed), begin.airshipTransfer, begin.requestId, begin.admissionStatus, begin.sourceAdmissionStatus
                    };
                    if (egressAllowed(runtime_, failure))
                    {
                        PublishCaptured(envelope.scope, failure);
                    }
                    PublishCaptured(envelope.scope, bahamut::ipc::ClientBoundPackets{ begin.sessionId, {} });
                    return false;
                }
            }
            sessionHighWater_.insert_or_assign(envelope.scope.sessionId, envelope.scope);
        }
        else if (!retainedResult && !exactEnd && (binding == sessionScopes_.end() || binding->second.scope != envelope.scope))
        {
            const auto highWater = sessionHighWater_.find(envelope.scope.sessionId);
            if (!std::holds_alternative<bahamut::ipc::SessionEnd>(envelope.message) ||
                runtime_.Sessions().Contains(envelope.scope.sessionId) ||
                (highWater != sessionHighWater_.end() &&
                 (envelope.scope.worldRegistrationGeneration < highWater->second.worldRegistrationGeneration ||
                  (envelope.scope.worldRegistrationGeneration == highWater->second.worldRegistrationGeneration &&
                   envelope.scope.attachmentGeneration < highWater->second.attachmentGeneration))))
            {
                return false;
            }
        }
        if (!retainedResult && !exactEnd && !std::holds_alternative<bahamut::ipc::SessionBegin>(envelope.message) &&
            (!std::holds_alternative<bahamut::ipc::SessionEnd>(envelope.message) || runtime_.Sessions().Contains(envelope.scope.sessionId)) &&
            CaptureMapSessionScope(runtime_.Sessions(), envelope.scope.sessionId) != envelope.scope)
        {
            return false;
        }
        if (end && !exactEnd)
        {
            if (binding != sessionScopes_.end() && binding->second.active)
            {
                channel_.DiscardScope(peer, envelope.scope);
            }
            sessionHighWater_.insert_or_assign(envelope.scope.sessionId, envelope.scope);
            if (binding == sessionScopes_.end())
            {
                binding = sessionScopes_.emplace(envelope.scope.sessionId, SessionBinding{ envelope.scope, *end, {}, {}, false }).first;
            }
            else
            {
                binding->second.scope  = envelope.scope;
                binding->second.end    = *end;
                binding->second.active = false;
            }
        }
        if (!retainedResult && binding != sessionScopes_.end() && !binding->second.active &&
            !std::holds_alternative<bahamut::ipc::SessionEnd>(envelope.message) && !std::holds_alternative<bahamut::ipc::SessionBegin>(envelope.message))
        {
            return false;
        }
    }
    bool handled = false;
    if (kind == bahamut::ipc::MessageScope::Peer)
    {
        handled = dispatch(peer, envelope);
    }
    else
    {
        const MapRuntime::OperationScope operation(runtime_);
        handled = dispatch(peer, envelope);
    }
    if (handled)
    {
        if (const auto* end = std::get_if<bahamut::ipc::SessionEnd>(&envelope.message))
        {
            const auto binding = sessionScopes_.find(envelope.scope.sessionId);
            if (binding != sessionScopes_.end() && binding->second.scope == envelope.scope)
            {
                binding->second.end = *end;
            }
        }
        lastWorldMessageMillis_ = nowMillis;
    }
    return handled;
}

bool IpcClient::DispatchScopedEnvelope(const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope)
{
    const auto previous = std::exchange(requestScope_, envelope.scope);
    const bool handled  = std::visit([&](const auto& message)
                                     {
                                        using T        = std::decay_t<decltype(message)>;
                                        bool knownType = true;
                                        if constexpr (std::is_same_v<T, bahamut::ipc::RecruitmentStatusCommand>)
                                        {
                                            if (!bahamut::ipc::ValidRecruitmentStatusCommand(message))
                                            {
                                                return false;
                                            }
                                            HandleRecruitmentStatus(message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::SessionBegin>)
                                        {
                                            const auto binding = sessionScopes_.find(message.sessionId);
                                            if (binding != sessionScopes_.end() && binding->second.scope == envelope.scope &&
                                                CaptureMapSessionScope(runtime_.Sessions(), message.sessionId) == envelope.scope)
                                            {
                                                if (!binding->second.begin || !binding->second.beginOutcome || bahamut::ipc::ToBytes(*binding->second.begin) != bahamut::ipc::ToBytes(message))
                                                {
                                                    return false;
                                                }
                                                if (egressAllowed(runtime_, *binding->second.beginOutcome))
                                                {
                                                    PublishCaptured(envelope.scope, *binding->second.beginOutcome);
                                                }
                                                SendClientBoundEnvelope(message.sessionId, {});
                                            }
                                            else
                                            {
                                                HandleMessage_SessionBegin(peer, message);
                                            }
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::SessionEnd>)
                                        {
                                            HandleMessage_SessionEnd(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::SessionLinkDead>)
                                        {
                                            HandleMessage_SessionLinkDead(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::ClientPacketRelay>)
                                        {
                                            HandleMessage_ClientPacketRelay(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::MapDrainPendingSends>)
                                        {
                                            HandleMessage_MapDrainPendingSends(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::PartySync>)
                                        {
                                            HandleMessage_PartySync(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::TradeSync>)
                                        {
                                            HandleMessage_TradeSync(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::WorldError>)
                                        {
                                            HandleMessage_WorldError(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::LinkshellResult>)
                                        {
                                            HandleMessage_LinkshellResult(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::LinkshellPlate>)
                                        {
                                            HandleMessage_LinkshellPlate(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::SocialPresenceResult>)
                                        {
                                            HandleMessage_SocialPresenceResult(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::PlayerSearchPeerCollectRequest>)
                                        {
                                            bahamut::ipc::SocialPresenceRequest request;
                                            request.sessionId          = message.sessionId;
                                            request.requestId          = message.queryId;
                                            request.targetCharacterIds = message.targetCharacterIds;
                                            request.searchFilters      = message.searchFilters;
                                            request.requesterName      = message.requesterName;
                                            request.playerSearch       = true;
                                            auto collected             = runtime_.Sessions().CollectPlayerSearchRows(request);
                                            PublishCaptured(envelope.scope, bahamut::ipc::PlayerSearchPeerCollectResult{ message.sessionId, message.queryId, collected.searchFailed, std::move(collected.searchRows) });
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::SocialBlacklistChanged>)
                                        {
                                            HandleMessage_SocialBlacklistChanged(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::Heartbeat>)
                                        {
                                            HandleMessage_Heartbeat(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::MapAdmissionQuery>)
                                        {
                                            HandleMessage_MapAdmissionQuery(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::MapAdmissionChallenge>)
                                        {
                                            HandleMessage_MapAdmissionChallenge(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::MapAdmissionConfirm>)
                                        {
                                            HandleMessage_MapAdmissionConfirm(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::MapAdmissionState>)
                                        {
                                            HandleMessage_MapAdmissionState(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::MapAdmissionClosePublished>)
                                        {
                                            HandleMessage_MapAdmissionClosePublished(peer, message);
                                        }
                                        else if constexpr (std::is_same_v<T, bahamut::ipc::MapAdmissionRelease>)
                                        {
                                            HandleMessage_MapAdmissionRelease(peer, message);
                                        }
                                        else
                                        {
                                            knownType = false;
                                        }
                                        return knownType;
                                     },
                                     envelope.message);
    requestScope_       = previous;
    return handled;
}

void IpcClient::PublishCaptured(const bahamut::ipc::IpcScope& scope, const bahamut::ipc::AnyMessage& message)
{
    if (association_ && !retiringAssociation_ && scope.peerIncarnation == *association_)
    {
        if (channel_.Publish(worldIpp_, { scope, message }) == bahamut::ipc::PublicationResult::Rejected)
        {
            PauseGameplay();
        }
    }
}

void IpcClient::SendBackendMessage(const bahamut::ipc::AnyMessage& message)
{
    const auto kind = std::visit([]<typename T>(const T&)
                                 {
                                     return bahamut::ipc::ScopeOf(bahamut::ipc::kMessageTypeV<T>);
                                 },
                                 message);
    if (association_ && kind == bahamut::ipc::MessageScope::Peer)
    {
        PublishCaptured({ bahamut::ipc::MessageScope::Peer, 0, 0, 0, *association_ }, message);
    }
    else if (requestScope_)
    {
        PublishCaptured(*requestScope_, message);
    }
}

void IpcClient::SendScopedResult(std::uint32_t sessionId, MapRuntimeResult processed, std::vector<bahamut::protocol::SubPacket> clientSends, bool unsolicited)
{
    const MapRuntime::QueuedZoneRequestScope queuedRequests(runtime_, processed);
    const auto                               responseScope = requestScope_.value_or(processed.scope);
    if (responseScope.kind != bahamut::ipc::MessageScope::Session)
    {
        return;
    }
    if (processed.scope.kind == bahamut::ipc::MessageScope::Session && processed.scope != responseScope)
    {
        if (!requestScope_)
        {
            return;
        }
        clientSends.clear();
    }
    if (!requestScope_ && CaptureMapSessionScope(runtime_.Sessions(), sessionId) != responseScope)
    {
        return;
    }
    if (const auto* current = runtime_.Sessions().GetSession(sessionId);
        current && current->freshAirshipReloadStatus && current->airshipPendingHeld)
    {
        clientSends.clear();
    }
    StampGameMessageTimestamps(clientSends);
    if (processed.error == MapRuntimeError::None && HasCppModules())
    {
        NotifyCppModulesOutgoing(clientSends);
    }
    std::unordered_map<std::uint32_t, std::vector<bahamut::protocol::SubPacket>> recipients;
    std::erase_if(clientSends, [&](const auto& packet)
                  {
                      if (packet.header.targetId == 0 || packet.header.targetId == sessionId)
                      {
                          return false;
                      }
                      const auto target = processed.recipientScopes.find(packet.header.targetId);
                      if (target != processed.recipientScopes.end() && CaptureMapSessionScope(runtime_.Sessions(), target->first) == target->second)
                      {
                          recipients[target->first].push_back(packet);
                      }
                      return true;
                  });
    auto stream = SerializeSubPackets(clientSends);
    PublishCaptured(responseScope, bahamut::ipc::ClientBoundPackets{ sessionId, stream.value_or(std::vector<std::uint8_t>{}), unsolicited });
    for (const auto& [id, packets] : recipients)
    {
        auto recipientStream = SerializeSubPackets(packets);
        if (recipientStream)
        {
            PublishCaptured(processed.recipientScopes.at(id), bahamut::ipc::ClientBoundPackets{ id, std::move(*recipientStream), true });
        }
    }
    for (auto& [scope, packets] : processed.scopedClientSends)
    {
        if (CaptureMapSessionScope(runtime_.Sessions(), scope.sessionId) == scope)
        {
            StampGameMessageTimestamps(packets);
            auto capturedStream = SerializeSubPackets(packets);
            if (capturedStream)
            {
                PublishCaptured(scope, bahamut::ipc::ClientBoundPackets{ scope.sessionId, std::move(*capturedStream), true });
            }
        }
    }
    if (processed.error != MapRuntimeError::None)
    {
        for (const auto& envelope : processed.scopedBackendSends)
        {
            if (const auto* request = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&envelope.message))
            {
                runtime_.Movement().DiscardQueuedZoneChangeRequest(*request);
            }
        }
    }
    const auto& sends = processed.error == MapRuntimeError::None ? processed.scopedBackendSends : processed.scopedTerminalTradeCancels;
    for (const auto& envelope : sends)
    {
        const bool terminal = std::holds_alternative<bahamut::ipc::SessionEndConfirm>(envelope.message);
        // An ending leader's session is already erased when its trust removals publish, so
        // its scope no longer matches. World is still owed the removals before the confirm.
        const auto* trustRemoval     = std::get_if<bahamut::ipc::TrustRemove>(&envelope.message);
        const bool  endedLeaderTrust = trustRemoval != nullptr && envelope.scope.kind == bahamut::ipc::MessageScope::Session &&
                                       envelope.scope.sessionId == trustRemoval->leaderSessionId &&
                                       runtime_.Sessions().GetSession(trustRemoval->leaderSessionId) == nullptr;
        if (!terminal && !endedLeaderTrust && envelope.scope.kind != bahamut::ipc::MessageScope::Peer &&
            CaptureMapSessionScope(runtime_.Sessions(), envelope.scope.sessionId) != envelope.scope)
        {
            continue;
        }
        if (const auto* request = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&envelope.message);
            request && !runtime_.Movement().PublishZoneChangeRequest(*request))
        {
            continue;
        }
        if (const auto* confirm = std::get_if<bahamut::ipc::SessionBeginConfirm>(&envelope.message);
            confirm && !runtime_.Movement().OwnsSessionBeginConfirm(*confirm))
        {
            continue;
        }
        const auto* endConfirm   = std::get_if<bahamut::ipc::SessionEndConfirm>(&envelope.message);
        const auto* liveSession  = endConfirm ? runtime_.Sessions().GetSession(endConfirm->sessionId) : nullptr;
        const bool  olderConfirm = liveSession && endConfirm->errorCode == 0 &&
                                   endConfirm->worldRegistrationGeneration < liveSession->worldRegistrationGeneration;
        if (egressAllowed(runtime_, envelope.message, olderConfirm))
        {
            PublishCaptured(envelope.scope, envelope.message);
        }
    }
}

bool IpcClient::CloseAssociation(bahamut::ipc::IpcPeer& peers, const bahamut::ipc::IpcFault& fault)
{
    const auto closure = peers.Closure(fault.peer);
    if (!closure || closure->peerIncarnation != fault.peerIncarnation || fault.peer != worldIpp_ ||
        !association_ || *association_ != fault.peerIncarnation)
    {
        return false;
    }
    if (!retiringAssociation_)
    {
        retiringAssociation_ = fault.peerIncarnation;
        PauseGameplay();
        closeRetryPending_ = true;
        closurePasses_     = 0;
        lastWorldMessageMillis_.reset();
        runtime_.EndAllSessionsForPeerLoss();
    }
    const auto holdsClosure = [&](const char* gate)
    {
        // Logged on the first pass and every 30th after it.
        if (closurePasses_++ % 30 == 0)
        {
            ShowWarningFmt("ipc: world closure held by {} (sessions={}) on pass {}", gate, runtime_.Sessions().Count(), closurePasses_);
        }
        return false;
    };
    if (runtime_.Sessions().Count() != 0)
    {
        return holdsClosure("live sessions");
    }
    if (runtime_.HasOwedSessionEnds())
    {
        return holdsClosure("owed session ends");
    }
    if (!runtime_.Movement().FlushDirtyPositions().Succeeded())
    {
        return holdsClosure("dirty position flush");
    }
    if (!peers.AcknowledgeClosure(fault.peer, fault.peerIncarnation))
    {
        return false;
    }
    ShowInfoFmt("ipc: world closure acknowledged after {} held passes; re-associating", closurePasses_);
    closurePasses_ = 0;
    sessionScopes_.clear();
    retainedSessionEnds_.clear();
    sessionHighWater_.clear();
    association_.reset();
    retiringAssociation_.reset();
    closeRetryPending_ = false;
    return true;
}

void IpcClient::CheckAssociationTimeout(bahamut::ipc::IpcPeer& peers, std::uint64_t now)
{
    if (association_ && !retiringAssociation_ && lastWorldMessageMillis_ && now >= *lastWorldMessageMillis_ &&
        now - *lastWorldMessageMillis_ >= bahamut::ipc::PeerTimeoutMillis() && peers.IsCurrent(worldIpp_, *association_))
    {
        ShowWarningFmt("ipc: world silent for {} ms (limit {} ms); closing association", now - *lastWorldMessageMillis_, bahamut::ipc::PeerTimeoutMillis());
        peers.Close(worldIpp_, *association_, bahamut::ipc::IpcFaultReason::PeerUnavailable);
    }
}

void IpcClient::PumpIncoming(std::uint64_t nowMillis)
{
    peers_.Tick(nowMillis);
    const auto settle = [&]()
    {
        for (const auto& peer : channel_.ConfiguredPeers())
        {
            if (const auto fault = peers_.Closure(peer))
            {
                static_cast<void>(CloseAssociation(peers_, *fault));
            }
            if (peers_.Current(peer))
            {
                static_cast<void>(BindAssociation(peers_, peer));
            }
            else if (!peers_.Closure(peer))
            {
                static_cast<void>(peers_.Start(peer, nowMillis));
            }
        }
    };
    settle();
    bahamut::ipc::Ipp                 peer;
    bahamut::ipc::IpcEnvelope         envelope;
    bahamut::ipc::IncomingReservation reservation;
    for (std::size_t count = 0; !recruitmentResuming_ && count < bahamut::ipc::IpcTransport::kBatchOperations && channel_.TryReceive(peer, envelope, reservation); ++count)
    {
        if (envelope.scope.kind == bahamut::ipc::MessageScope::Bootstrap)
        {
            static_cast<void>(peers_.ProcessBootstrap(peer, envelope, nowMillis));
            settle();
            continue;
        }
        static_cast<void>(ProcessValidatedEnvelope(peers_, peer, envelope, nowMillis, [this](const auto& source, const auto& received)
                                                   {
                                                       return DispatchScopedEnvelope(source, received);
                                                   },
                                                   std::move(reservation)));
        peers_.Tick(nowMillis);
        settle();
    }
    // Judged after the drain so traffic queued during a stall counts first.
    CheckAssociationTimeout(peers_, nowMillis);
    settle();
    if (!GameplayHeld() && !gameplayPaused_)
    {
        for (std::size_t count = 0; count < bahamut::ipc::IpcTransport::kBatchOperations && ReplayDeferred(false); ++count)
        {
        }
    }
    TickPeerLiveness(nowMillis);
}

void IpcClient::TickPeerLiveness(std::uint64_t nowMillis)
{
    const MapRuntime::OperationScope operation(runtime_);
    if (std::exchange(closeRetryPending_, false))
    {
        lastHeartbeatSentMillis_ = nowMillis;
        return;
    }
    bool heartbeatDue = false;
    if (!lastHeartbeatSentMillis_.has_value() ||
        (nowMillis > *lastHeartbeatSentMillis_ ? nowMillis - *lastHeartbeatSentMillis_ : 0) >=
            bahamut::ipc::kIpcHeartbeatIntervalMillis)
    {
        heartbeatDue             = true;
        lastHeartbeatSentMillis_ = nowMillis;
        SendBackendMessage(bahamut::ipc::Heartbeat{ {}, runtime_.AdmissionIncarnation() });
        for (const auto& hold : runtime_.IdleAdmissionHolds())
        {
            SendBackendMessage(hold);
        }
    }

    // Terminal cleanup keeps its heartbeat cadence after the gameplay pause.
    if (association_ && heartbeatDue && (retiringAssociation_ || !GameplayHeld()))
    {
        runtime_.RetryOwedSessionEnds();
    }
    if (association_ && !retiringAssociation_ && heartbeatDue && !GameplayHeld())
    {
        for (const auto id : runtime_.Sessions().SessionIds())
        {
            if (runtime_.Movement().HasPendingFreshAirshipPublication(id))
            {
                auto pending = runtime_.ProcessDrainPendingSends(id);
                if (!pending.backendSends.empty() || !pending.clientSends.empty())
                {
                    SendProcessedResult(id, std::move(pending), true);
                }
            }
        }
    }
}

void IpcClient::PushPendingSends()
{
    if (GameplayHeld() && !replayingDeferred_)
    {
        return;
    }
    for (const std::uint32_t sessionId : runtime_.Sessions().SessionIds())
    {
        const MapSession* session = runtime_.Sessions().GetSession(sessionId);
        // Backend sends queued by a server tick have no client packet to carry them.
        // A trust has no World peer, so nothing is drained for it.
        if (session == nullptr || !session->zoneInComplete || session->isLinkDead || session->isClientless)
        {
            continue;
        }
        MapRuntimeResult pending = runtime_.ProcessDrainPendingSends(sessionId);
        if (!pending.clientSends.empty() || !pending.backendSends.empty() || !pending.scopedBackendSends.empty())
        {
            SendProcessedResult(sessionId, std::move(pending), true);
        }
    }
}

void IpcClient::HandleMessage_SessionBegin(const bahamut::ipc::Ipp&, const bahamut::ipc::SessionBegin& message)
{
    MapRuntimeResult processed;
    if (!message.isLogin && !message.requestId.Valid())
    {
        processed.error       = MapRuntimeError::PacketProcessorFailed;
        processed.packetError = MapPacketProcessorError::InvalidPacket;
    }
    else
    {
        processed = runtime_.ProcessSessionBegin(message, requestScope_.value_or(bahamut::ipc::IpcScope{}));
    }
    auto errorCode = static_cast<std::uint16_t>(processed.error);
    if (errorCode == 0 && std::none_of(processed.backendSends.begin(), processed.backendSends.end(), [](const auto& send)
                                       {
                                           return std::holds_alternative<bahamut::ipc::SessionBeginConfirm>(send);
                                       }))
    {
        errorCode = static_cast<std::uint16_t>(MapRuntimeError::CharacterSaveFailed);
    }
    if (requestScope_)
    {
        const auto previous = sessionScopes_.find(message.sessionId);
        if (errorCode == 0 && previous != sessionScopes_.end() && previous->second.scope != *requestScope_)
        {
            channel_.DiscardScope(worldIpp_, previous->second.scope);
        }
        if (errorCode == 0 && !BindSession(*requestScope_))
        {
            errorCode = static_cast<std::uint16_t>(MapRuntimeError::MissingSession);
        }
        if (errorCode == 0)
        {
            sessionScopes_.at(message.sessionId).begin = message;
        }
        const auto*                       admitted        = runtime_.Sessions().GetSession(message.sessionId);
        const auto                        admissionStatus = errorCode == 0 && admitted ? admitted->admissionStatus : message.admissionStatus;
        bahamut::ipc::SessionBeginConfirm outcome{ message.sessionId, errorCode, message.airshipTransfer, message.requestId, admissionStatus, message.sourceAdmissionStatus };
        if (errorCode == 0)
        {
            for (const auto& send : processed.backendSends)
            {
                if (const auto* confirm = std::get_if<bahamut::ipc::SessionBeginConfirm>(&send); confirm && confirm->sessionId == message.sessionId)
                {
                    outcome = *confirm;
                    break;
                }
            }
            sessionScopes_.at(message.sessionId).beginOutcome = outcome;
        }
        if (errorCode != 0)
        {
            channel_.DiscardScope(worldIpp_, *requestScope_);
        }
        if (egressAllowed(runtime_, outcome))
        {
            PublishCaptured(*requestScope_, outcome);
        }
        std::erase_if(processed.scopedBackendSends, [](const auto& envelope)
                      {
                          return std::holds_alternative<bahamut::ipc::SessionBeginConfirm>(envelope.message);
                      });
        if (errorCode != 0)
        {
            processed.clientSends.clear();
            processed.zoneInClientSends.clear();
        }
        processed.scope = *requestScope_;
        SendProcessedResult(message.sessionId, std::move(processed));
        return;
    }
    SendProcessedResult(message.sessionId, std::move(processed), message.isLogin && message.requestId.Valid() && bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer));
    if (errorCode != 0)
    {
        const bahamut::ipc::AnyMessage failure = bahamut::ipc::SessionBeginConfirm{
            message.sessionId, errorCode, message.airshipTransfer, message.requestId, message.admissionStatus, message.sourceAdmissionStatus
        };
        if (egressAllowed(runtime_, failure))
        {
            SendBackendMessage(failure);
        }
    }
}

void IpcClient::HandleMessage_SessionEnd(const bahamut::ipc::Ipp&, const bahamut::ipc::SessionEnd& message)
{
    const bool       reloadOnly = runtime_.Movement().IsFreshAirshipSessionEnd(message);
    MapRuntimeResult processed;
    if (message.destination.destinationZoneId != 0 && !message.requestId.Valid())
    {
        processed.error       = MapRuntimeError::PacketProcessorFailed;
        processed.packetError = MapPacketProcessorError::InvalidPacket;
    }
    else
    {
        processed = runtime_.ProcessSessionEnd(message, requestScope_.value_or(bahamut::ipc::IpcScope{}));
    }
    const auto errorCode = static_cast<std::uint16_t>(processed.error);
    if (requestScope_)
    {
        const auto pending = std::find_if(retainedSessionEnds_.begin(), retainedSessionEnds_.end(), [&](const auto& end)
                                          {
                                              return end.scope == *requestScope_;
                                          });
        if (processed.error == MapRuntimeError::CharacterSaveFailed && pending == retainedSessionEnds_.end())
        {
            // Keep the exact End through replacement and lost confirmations until peer closure.
            retainedSessionEnds_.push_back({ *requestScope_, message });
        }
    }
    SendProcessedResult(message.sessionId, std::move(processed), reloadOnly);
    if (errorCode != 0)
    {
        // A failed save or held transaction never releases world ownership.
        const bahamut::ipc::AnyMessage failure = bahamut::ipc::SessionEndConfirm{
            message.sessionId, errorCode, message.destination.destinationZoneId, message.worldRegistrationGeneration, message.airshipTransfer, message.requestId, message.admissionStatus, message.destinationAdmissionStatus
        };
        if (egressAllowed(runtime_, failure))
        {
            SendBackendMessage(failure);
        }
    }
}

void IpcClient::HandleMessage_SessionLinkDead(const bahamut::ipc::Ipp&, const bahamut::ipc::SessionLinkDead& message)
{
    // Fire-and-forget like Heartbeat: world dispatches this outside the
    // reply-counted client exchange, so replying here would decrement a
    // pendingBurstReplies count that was never incremented for it.
    MapRuntimeResult processed = runtime_.ProcessSessionLinkDead(message);
    if (processed.error != MapRuntimeError::None)
    {
        ShowErrorFmt("ipc: SessionLinkDead processing failed for session {}; dropping", message.sessionId);
    }
}

void IpcClient::HandleMessage_PartySync(const bahamut::ipc::Ipp&, const bahamut::ipc::PartySync& message)
{
    SendProcessedResult(message.sessionId, runtime_.Social().ProcessPartySync(message), true);
}

void IpcClient::HandleMessage_TradeSync(const bahamut::ipc::Ipp&, const bahamut::ipc::TradeSync& message)
{
    EventRuntimeResult processed;
    if (message.cancel || message.relationGroupId == 0)
    {
        const MapSession* session = runtime_.Sessions().GetSession(message.sessionId);
        if (session == nullptr || !session->activeTradeTransaction.has_value() ||
            message.relationGroupId == 0 ||
            session->activeTradeTransaction->relationGroupId != message.relationGroupId)
        {
            return;
        }
        processed = runtime_.Inventory().CancelTradeTransaction(message.sessionId);
    }
    else
    {
        processed = runtime_.Inventory().StartTradeTransaction(
            message.relationGroupId,
            message.sessionId,
            message.otherActorId);
        if (!processed.Succeeded())
        {
            SendBackendMessage(
                bahamut::ipc::TradeCancel{
                    message.sessionId,
                    message.relationGroupId });
        }
    }
    if (!processed.Succeeded())
    {
        ShowErrorFmt(
            "ipc: TradeSync processing failed for session {}; error={}",
            message.sessionId,
            static_cast<int>(processed.error));
    }

    std::vector<std::uint8_t> response;
    if (!processed.clientSends.empty())
    {
        StampGameMessageTimestamps(processed.clientSends);
        std::optional<std::vector<std::uint8_t>> serialized =
            SerializeSubPackets(processed.clientSends);
        if (!serialized.has_value())
        {
            ShowErrorFmt("ipc: TradeSync client-send serialization failed for session {}", message.sessionId);
        }
        else
        {
            response = std::move(*serialized);
        }
    }

    SendClientBoundEnvelope(message.sessionId, std::move(response));
}

void IpcClient::HandleMessage_MapDrainPendingSends(const bahamut::ipc::Ipp&, const bahamut::ipc::MapDrainPendingSends& message)
{
    SendProcessedResult(message.sessionId, runtime_.ProcessDrainPendingSends(message.sessionId));
}

void IpcClient::HandleMessage_WorldError(const bahamut::ipc::Ipp&, const bahamut::ipc::WorldError& message)
{
    SendProcessedResult(message.sessionId, runtime_.Movement().ProcessWorldError(message), bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer));
}

void IpcClient::HandleMessage_LinkshellResult(const bahamut::ipc::Ipp&, const bahamut::ipc::LinkshellResult& message)
{
    SendProcessedResult(message.sessionId, runtime_.Social().ProcessLinkshellResult(message));
}

void IpcClient::HandleMessage_LinkshellPlate(const bahamut::ipc::Ipp&, const bahamut::ipc::LinkshellPlate& message)
{
    SendProcessedResult(message.sessionId, runtime_.Social().ProcessLinkshellPlate(message));
}

void IpcClient::HandleMessage_ClientPacketRelay(const bahamut::ipc::Ipp&, const bahamut::ipc::ClientPacketRelay& message)
{
    ProcessClientPacketStream(message.sessionId, message.stream);
}

void IpcClient::HandleMessage_Heartbeat(const bahamut::ipc::Ipp&, const bahamut::ipc::Heartbeat& message)
{
    runtime_.ObserveWorldIncarnation(message.worldIncarnation);
    // PumpIncoming already recorded this arrival as liveness before
    // dispatching. There is nothing else to do and no envelope reply.
}

// None of the handlers below send a ClientBoundPackets envelope: these types
// never reach the runtime, so there is nothing to reply with (see the
// one-envelope-per-handled-message invariant in ipc_client.h).

void IpcClient::HandleMessage_EmptyStruct(const bahamut::ipc::Ipp&, const bahamut::ipc::EmptyStruct&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kEmptyStructName);
}

void IpcClient::HandleMessage_SessionBeginConfirm(const bahamut::ipc::Ipp&, const bahamut::ipc::SessionBeginConfirm&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kSessionBeginConfirmName);
}

void IpcClient::HandleMessage_SessionEndConfirm(const bahamut::ipc::Ipp&, const bahamut::ipc::SessionEndConfirm&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kSessionEndConfirmName);
}

void IpcClient::HandleMessage_WorldRequestZoneChange(const bahamut::ipc::Ipp&, const bahamut::ipc::WorldRequestZoneChange&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kWorldRequestZoneChangeName);
}

void IpcClient::HandleMessage_PartyInvite(const bahamut::ipc::Ipp&, const bahamut::ipc::PartyInvite&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kPartyInviteName);
}

void IpcClient::HandleMessage_TradeOffer(const bahamut::ipc::Ipp&, const bahamut::ipc::TradeOffer&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kTradeOfferName);
}

void IpcClient::HandleMessage_TradeCancel(const bahamut::ipc::Ipp&, const bahamut::ipc::TradeCancel&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kTradeCancelName);
}

void IpcClient::HandleMessage_TradeAccept(const bahamut::ipc::Ipp&, const bahamut::ipc::TradeAccept&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kTradeAcceptName);
}

void IpcClient::HandleMessage_PartyModify(const bahamut::ipc::Ipp&, const bahamut::ipc::PartyModify&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kPartyModifyName);
}

void IpcClient::HandleMessage_PartyLeave(const bahamut::ipc::Ipp&, const bahamut::ipc::PartyLeave&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kPartyLeaveName);
}

void IpcClient::HandleMessage_TrustAdd(const bahamut::ipc::Ipp&, const bahamut::ipc::TrustAdd&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kTrustAddName);
}

void IpcClient::HandleMessage_TrustRemove(const bahamut::ipc::Ipp&, const bahamut::ipc::TrustRemove&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kTrustRemoveName);
}

void IpcClient::HandleMessage_GroupInviteResult(const bahamut::ipc::Ipp&, const bahamut::ipc::GroupInviteResult&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kGroupInviteResultName);
}

void IpcClient::HandleMessage_CreateLinkshell(const bahamut::ipc::Ipp&, const bahamut::ipc::CreateLinkshell&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kCreateLinkshellName);
}

void IpcClient::HandleMessage_ModifyLinkshell(const bahamut::ipc::Ipp&, const bahamut::ipc::ModifyLinkshell&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kModifyLinkshellName);
}

void IpcClient::HandleMessage_DeleteLinkshell(const bahamut::ipc::Ipp&, const bahamut::ipc::DeleteLinkshell&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kDeleteLinkshellName);
}

void IpcClient::HandleMessage_LinkshellChange(const bahamut::ipc::Ipp&, const bahamut::ipc::LinkshellChange&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kLinkshellChangeName);
}

void IpcClient::HandleMessage_LinkshellInvite(const bahamut::ipc::Ipp&, const bahamut::ipc::LinkshellInvite&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kLinkshellInviteName);
}

void IpcClient::HandleMessage_LinkshellInviteCancel(const bahamut::ipc::Ipp&, const bahamut::ipc::LinkshellInviteCancel&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kLinkshellInviteCancelName);
}

void IpcClient::HandleMessage_LinkshellLeave(const bahamut::ipc::Ipp&, const bahamut::ipc::LinkshellLeave&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kLinkshellLeaveName);
}

void IpcClient::HandleMessage_LinkshellRankChange(const bahamut::ipc::Ipp&, const bahamut::ipc::LinkshellRankChange&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kLinkshellRankChangeName);
}

void IpcClient::HandleMessage_ClientBoundPackets(const bahamut::ipc::Ipp&, const bahamut::ipc::ClientBoundPackets&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kClientBoundPacketsName);
}

void IpcClient::HandleMessage_SocialPresenceRequest(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::SocialPresenceRequest& message)
{
    static_cast<void>(worldIpp);
    if (message.playerSearch)
    {
        SendBackendMessage(runtime_.Sessions().CollectPlayerSearchRows(message));
    }
}

void IpcClient::HandleMessage_SocialPresenceResult(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::SocialPresenceResult& message)
{
    static_cast<void>(worldIpp);
    SendProcessedResult(message.sessionId, runtime_.Social().ProcessSocialPresenceResult(message));
}

void IpcClient::HandleMessage_SocialBlacklistChanged(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::SocialBlacklistChanged& message)
{
    static_cast<void>(worldIpp);
    static_cast<void>(message);
}

void IpcClient::HandleMessage_RetainerRosterChanged(const bahamut::ipc::Ipp&, const bahamut::ipc::RetainerRosterChanged&)
{
    ShowWarningFmt("ipc: map received unexpected message type {}; dropping", bahamut::ipc::kRetainerRosterChangedName);
}

void IpcClient::HandleUnknownMessage(const bahamut::ipc::Ipp&, std::span<const std::uint8_t> message)
{
    ShowWarningFmt("ipc: map received an unrecognized message type; dropping ({} bytes)", message.size());
}

namespace
{

void prependEarlierSends(MapRuntimeResult& processed, MapRuntimeResult earlier)
{
    const std::size_t shift = earlier.clientSends.size();
    if (shift != 0U)
    {
        processed.clientSends.insert(
            processed.clientSends.begin(),
            std::make_move_iterator(earlier.clientSends.begin()),
            std::make_move_iterator(earlier.clientSends.end()));
        for (ZoneInClientSendSegment& segment : processed.zoneInClientSendSegments)
        {
            segment.clientSendInsertIndex += shift;
        }
    }
    if (!earlier.backendSends.empty())
    {
        // The published list is scopedBackendSends; backendSends only mirrors it for diagnostics.
        // Earlier queued sends precede this packet's own, as their client sends do, so a queued
        // TrustAdd cannot land after a later party leave.
        processed.scopedBackendSends.insert(
            processed.scopedBackendSends.begin(),
            std::make_move_iterator(earlier.scopedBackendSends.begin()),
            std::make_move_iterator(earlier.scopedBackendSends.end()));
        processed.recipientScopes.insert(earlier.recipientScopes.begin(), earlier.recipientScopes.end());
        processed.scopedClientSends.insert(processed.scopedClientSends.end(), earlier.scopedClientSends.begin(), earlier.scopedClientSends.end());
        processed.backendSends.insert(
            processed.backendSends.begin(),
            std::make_move_iterator(earlier.backendSends.begin()),
            std::make_move_iterator(earlier.backendSends.end()));
    }
}

} // namespace

void IpcClient::ProcessClientPacketStream(std::uint32_t sessionId, std::span<const std::uint8_t> bytes)
{
    if (requestScope_)
    {
        const auto stream = bahamut::protocol::ParseSubPacketStream(bytes);
        if (!stream.Succeeded() || std::any_of(stream.packets.begin(), stream.packets.end(), [sessionId](const auto& packet)
                                               {
                                                   return packet.header.sourceId != sessionId;
                                               }))
        {
            SendClientBoundEnvelope(sessionId, {});
            return;
        }
    }

    // Tick output already queued for this session is older than this packet's reply.
    // Sent after it, a stale swing or HP update lands on top of a fresh result.
    MapRuntimeResult                         earlier = runtime_.ProcessDrainPendingSends(sessionId);
    const MapRuntime::QueuedZoneRequestScope earlierRequests(runtime_, earlier);
    MapRuntimeResult                         processed = runtime_.ProcessClientPacketStream(bytes);
    const MapRuntime::QueuedZoneRequestScope processedRequests(runtime_, processed);
    // Only this packet's own output: queued sends were mirrored, or broadcast, where they began.
    runtime_.MirrorPeerVisibleSends(sessionId, processed.clientSends);
    if (processed.error != MapRuntimeError::None)
    {
        // A failed result discards the drained queue, but World must still hear of a trust add
        // or removal, or its party keeps a member this Map no longer has.
        MapRuntimeResult trustSends;
        trustSends.scope = processed.scope;
        std::erase_if(earlier.scopedBackendSends, [&trustSends](bahamut::ipc::IpcEnvelope& envelope)
                      {
                          if (!std::holds_alternative<bahamut::ipc::TrustAdd>(envelope.message) &&
                              !std::holds_alternative<bahamut::ipc::TrustRemove>(envelope.message))
                          {
                              return false;
                          }
                          trustSends.scopedBackendSends.push_back(std::move(envelope));
                          return true;
                      });
        if (!trustSends.scopedBackendSends.empty())
        {
            std::erase_if(earlier.backendSends, [](const auto& message)
                          {
                              return std::holds_alternative<bahamut::ipc::TrustAdd>(message) ||
                                     std::holds_alternative<bahamut::ipc::TrustRemove>(message);
                          });
            SendProcessedResult(sessionId, std::move(trustSends));
        }
    }
    prependEarlierSends(processed, std::move(earlier));

    // Notify C++ modules only after successful client-relay processing.
    if (HasCppModules() && processed.error == MapRuntimeError::None)
    {
        bahamut::protocol::SubPacketStreamParseResult incoming = bahamut::protocol::ParseSubPacketStream(bytes);
        if (incoming.Succeeded())
        {
            NotifyCppModulesIncoming(incoming.packets);
        }
    }

    SendProcessedResult(sessionId, std::move(processed));
}

void IpcClient::SendProcessedResult(std::uint32_t sessionId, MapRuntimeResult processed, bool unsolicited)
{
    const bool hasSends    = !processed.clientSends.empty() || !processed.zoneInClientSends.empty() || !processed.scopedBackendSends.empty();
    const bool hasZoneWork = !processed.zoneInPlans.empty() || !processed.zoneInDispatchIntents.empty() || !processed.deferredZoneInDispatchIntents.empty();
    if (processed.error != MapRuntimeError::None)
    {
        ShowErrorFmt("ipc: stream processing failed for {}: runtimeError={} packetError={} parseError={} bytesRead={} luaMessage=\"{}\"",
                     worldIpp_.ToString(),
                     ToString(processed.error),
                     ToString(processed.packetError),
                     ToString(processed.parseError),
                     processed.bytesRead,
                     OneLine(processed.luaRuntimeStatus.message));
    }
    else if ((hasSends || hasZoneWork || !processed.events.empty()) &&
             (hasSends || hasZoneWork || !isMovementOnlyEventBatch(processed.events)))
    {
        std::ostringstream fields;
        if (processed.bytesRead != 0)
        {
            fields << "bytesRead=" << processed.bytesRead << ' ';
        }
        if (!processed.events.empty())
        {
            fields << "events=" << processed.events.size() << " actions=" << ActionSummary(processed.events) << ' ';
        }
        if (!processed.clientSends.empty())
        {
            fields << "clientSends=" << processed.clientSends.size() << ' ';
        }
        if (!processed.scopedBackendSends.empty())
        {
            fields << "backendSends=" << processed.scopedBackendSends.size() << ' ';
        }
        ShowInfoFmt("ipc: request from {}: {}", worldIpp_.ToString(), fields.str());
    }
    // Ordered once: OrderedClientSends moves the sends out of the result.
    auto clientSends = OrderedClientSends(processed);
    if (!processed.backendSends.empty())
    {
        DebugIpcFmt("ipc: backend messages for {}: {}", worldIpp_.ToString(), backendMessageNamesSummary(processed.backendSends));
    }
    SendScopedResult(sessionId, std::move(processed), std::move(clientSends), unsolicited);
}

void IpcClient::SendClientBoundEnvelope(std::uint32_t sessionId, std::vector<std::uint8_t> stream, bool unsolicited)
{
    if (requestScope_)
    {
        PublishCaptured(*requestScope_, bahamut::ipc::ClientBoundPackets{ sessionId, std::move(stream), unsolicited });
        return;
    }
    if (const auto* session = runtime_.Sessions().GetSession(sessionId);
        session && session->freshAirshipReloadStatus && session->airshipPendingHeld)
    {
        stream.clear();
    }
    SendBackendMessage(
        bahamut::ipc::ClientBoundPackets{ sessionId, std::move(stream), unsolicited });
}

void IpcClient::HandleMessage_MapAdmissionQuery(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionQuery& message)
{
    const auto reply = runtime_.QueryAdmission(message);
    if (reply && runtime_.AdmissionWriterOwned())
    {
        SendBackendMessage(*reply);
    }
}

void IpcClient::HandleMessage_MapAdmissionConfirm(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionConfirm& message)
{
    // A confirm that does not name its World cannot be ended by a restart.
    if (!message.worldIncarnation.Valid())
    {
        return;
    }
    const auto reply = runtime_.ConfirmAdmission(message);
    if (reply && runtime_.AdmissionWriterOwned() &&
        (!reply->ready || runtime_.AuthorizeAdmissionTraffic(reply->sessionId, { reply->incarnation, reply->grant })))
    {
        SendBackendMessage(*reply);
    }
}

void IpcClient::HandleMessage_MapAdmissionClosePublished(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionClosePublished& message)
{
    runtime_.ClosePublishedAdmission(message);
}

void IpcClient::HandleMessage_MapAdmissionRelease(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionRelease& message)
{
    runtime_.ReleaseAdmission(message);
}

void IpcClient::HandleMessage_MapAdmissionChallenge(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionChallenge&)
{
}

void IpcClient::HandleMessage_MapAdmissionState(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionState&)
{
}

} // namespace bahamut::map
