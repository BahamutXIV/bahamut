#pragma once

#include "client_session.h"
#include "deferred_backend_response.h"
#include "ipc.h"
#include "ipc/ipc_liveness.h"
#include "ipc/ipc_peer.h"
#include "ipp.h"
#include "ipp_message.h"
#include "route/route_table.h"
#include "route/session_handoff.h"
#include "zmq/channel.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bahamut::world
{

// Non-owning reactor state, valid only during one owner dispatch.
struct WorldIpcContext
{
    WorldClientSessionRegistry&                                     registry;
    const RouteTable&                                               routeTable;
    std::unordered_map<std::string, std::uint32_t>&                 peerSessions;
    std::unordered_map<std::string, WorldPeerChannel>&              peerChannels;
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses;
    std::size_t                                                     pendingBackendResponseByteLimit = std::numeric_limits<std::size_t>::max();
};

void StashWorldClientPacketSendForDelivery(WorldIpcContext& context, const WorldClientPacketSend& send);

class IpcServer final
{
public:
    explicit IpcServer(bahamut::ipc::Channel channel, bahamut::crypto::IpcNonceGenerator nonces = {});
    IpcServer(const IpcServer&)            = delete;
    IpcServer& operator=(const IpcServer&) = delete;

    // Dispatch preserves the envelope scope and returns true only for authorized traffic.
    using EnvelopeDispatch = std::function<bool(const bahamut::ipc::Ipp&, const bahamut::ipc::IpcEnvelope&)>;
    bool BindAssociation(const bahamut::ipc::IpcPeer& peers, const bahamut::ipc::Ipp& peer);
    bool BindSession(const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcScope& scope);
    void CheckAssociationTimeouts(bahamut::ipc::IpcPeer& peers, std::uint64_t nowMillis);
    bool ProcessValidatedEnvelope(WorldIpcContext& context, bahamut::ipc::IpcPeer& peers, const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope, std::uint64_t nowMillis, const EnvelopeDispatch& dispatch, bahamut::ipc::IncomingReservation reservation = {});
    bool CloseAssociation(WorldIpcContext& context, bahamut::ipc::IpcPeer& peers, const bahamut::ipc::IpcFault& fault, const std::function<void(const std::string&)>& closePeer, const std::function<void(std::span<const BackendSend>)>& dispatch);

    // Names the process for the admission-grant restart checks.
    void SetWorldIncarnation(const bahamut::ipc::AdmissionId& incarnation)
    {
        worldIncarnation_ = incarnation;
    }

    bool DispatchScopedEnvelope(const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope);
    void PumpIncoming(WorldIpcContext& context, std::uint64_t nowMillis = bahamut::ipc::SteadyMillisecondsNow(), const std::function<void(const std::string&)>& closePeer = {});
    void Shutdown();

    // Endpoints never heard from remain in boot grace and are not reported dead.
    [[nodiscard]] std::vector<bahamut::ipc::Ipp> TickPeerLiveness(
        std::uint64_t                      nowMillis,
        std::span<const bahamut::ipc::Ipp> endpoints,
        bahamut::ipc::IpcPeer*             peers = nullptr);

    // Returns sends actually published that owe a reply. A PartySync is
    // published but owes none, because its reply is marked unsolicited.
    [[nodiscard]] std::size_t DispatchBackendSends(std::span<const BackendSend> sends);
    // Scoped publication records its own reply balance, including admission release.
    [[nodiscard]] bahamut::ipc::PublicationResult PublishBackendSend(
        WorldIpcContext&             context,
        const BackendSend&           send,
        std::optional<std::uint64_t> worldPartyGroupId          = std::nullopt,
        bool                         worldPartyGroupInitialized = false);
    [[nodiscard]] std::size_t DispatchScopedBackendSends(
        WorldIpcContext&             context,
        std::span<const BackendSend> sends,
        std::optional<std::uint64_t> worldPartyGroupId          = std::nullopt,
        bool                         worldPartyGroupInitialized = false);
    void TickScopedOwners(WorldIpcContext& context, std::uint64_t nowMillis);

    void HandleMessage_MapAdmissionQuery(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionQuery& message);
    bool HandleMessage_MapAdmissionChallenge(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionChallenge& message);
    void HandleMessage_MapAdmissionConfirm(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionConfirm& message);
    void HandleMessage_MapAdmissionState(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionState& message);
    void HandleMessage_MapAdmissionClosePublished(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionClosePublished& message);
    void HandleMessage_MapAdmissionRelease(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionRelease& message);

    void HandleMessage_SessionBeginConfirm(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SessionBeginConfirm& message);
    void HandleMessage_SessionEndConfirm(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SessionEndConfirm& message);
    void HandleMessage_WorldRequestZoneChange(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::WorldRequestZoneChange& message);
    void HandleMessage_PartyModify(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::PartyModify& message);
    void HandleMessage_PartyLeave(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::PartyLeave& message);
    void HandleMessage_TrustAdd(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TrustAdd& message);
    void HandleMessage_TrustRemove(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TrustRemove& message);
    void HandleMessage_PartyInvite(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::PartyInvite& message);
    void HandleMessage_TradeOffer(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TradeOffer& message);
    void HandleMessage_TradeCancel(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TradeCancel& message);
    void HandleMessage_TradeAccept(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TradeAccept& message);
    void HandleMessage_GroupInviteResult(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::GroupInviteResult& message);
    void HandleMessage_CreateLinkshell(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::CreateLinkshell& message);
    void HandleMessage_ModifyLinkshell(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::ModifyLinkshell& message);
    void HandleMessage_DeleteLinkshell(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::DeleteLinkshell& message);
    void HandleMessage_LinkshellChange(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellChange& message);
    void HandleMessage_LinkshellInvite(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellInvite& message);
    void HandleMessage_LinkshellInviteCancel(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellInviteCancel& message);
    void HandleMessage_LinkshellLeave(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellLeave& message);
    void HandleMessage_LinkshellRankChange(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellRankChange& message);

    void HandleMessage_ClientBoundPackets(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::ClientBoundPackets& message);

    void HandleMessage_Heartbeat(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::Heartbeat& message);

    void HandleMessage_EmptyStruct(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::EmptyStruct& message);
    void HandleMessage_SessionBegin(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SessionBegin& message);
    void HandleMessage_SessionEnd(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SessionEnd& message);
    void HandleMessage_MapDrainPendingSends(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::MapDrainPendingSends& message);
    void HandleMessage_WorldError(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::WorldError& message);
    void HandleMessage_PartySync(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::PartySync& message);
    void HandleMessage_TradeSync(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::TradeSync& message);
    void HandleMessage_LinkshellResult(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellResult& message);
    void HandleMessage_LinkshellPlate(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::LinkshellPlate& message);
    void HandleMessage_ClientPacketRelay(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::ClientPacketRelay& message);
    void HandleMessage_SessionLinkDead(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::SessionLinkDead& message);
    void HandleMessage_SocialPresenceRequest(const bahamut::ipc::Ipp&, const bahamut::ipc::SocialPresenceRequest& message);
    void HandleMessage_SocialPresenceResult(const bahamut::ipc::Ipp&, const bahamut::ipc::SocialPresenceResult& message);
    void HandleMessage_PlayerSearchPeerCollectRequest(const bahamut::ipc::Ipp& peer, const bahamut::ipc::PlayerSearchPeerCollectRequest& message);
    void HandleMessage_PlayerSearchPeerCollectResult(const bahamut::ipc::Ipp& peer, const bahamut::ipc::PlayerSearchPeerCollectResult& message);
    void HandleMessage_SocialBlacklistChanged(const bahamut::ipc::Ipp&, const bahamut::ipc::SocialBlacklistChanged& message);
    void HandleMessage_RetainerRosterChanged(const bahamut::ipc::Ipp& mapIpp, const bahamut::ipc::RetainerRosterChanged& message);
    bool HandleRecruitmentStatusResult(const bahamut::ipc::Ipp& peer, const bahamut::ipc::RecruitmentStatusResult& message);
    void HandleUnknownMessage(const bahamut::ipc::Ipp& mapIpp, std::span<const std::uint8_t> message);

private:
    friend struct WorldIpcServerTestAccess;
    std::function<void(const WorldBackendSessionPlan&)> backendPlanObserver_;
    // A session admitted without the barrier holds no grant, and its Map
    // lifecycle messages carry none. A granted session accepts only its grant.
    // A Begin confirm names the Map registration its grant gains, and an End
    // confirm for a session whose Begin never confirmed echoes the bare grant.
    enum class GrantStage
    {
        Registered,
        BeginConfirm,
        EndConfirm
    };

    [[nodiscard]] bool AuthorizeGrant(const bahamut::ipc::Ipp& mapIpp, std::uint32_t sessionId, const bahamut::ipc::AdmissionStatus& admissionStatus, GrantStage stage) const;

    void ApplyWorldBackendSessionPlan(std::string_view messageType, const WorldBackendSessionPlan& plan);
    void FinishPlayerSearch(std::uint32_t sessionId, bool failed);

    struct RecruitmentTarget
    {
        bahamut::ipc::Ipp                                    peer;
        bahamut::ipc::IpcScope                               scope;
        bahamut::ipc::RecruitmentStatusCommand               command;
        std::optional<bahamut::ipc::RecruitmentStatusResult> held;
        bool                                                 released = false;
    };

    struct RecruitmentDecision
    {
        WorldRecruitmentWork                     work;
        bahamut::ipc::Ipp                        peer;
        bahamut::ipc::IpcScope                   applicantScope;
        bahamut::ipc::IpcScope                   posterScope;
        RecruitmentTime                          deadline;
        RecruitmentTime                          releaseDeadline;
        std::optional<WorldRecruitmentCandidate> candidate;
        std::vector<RecruitmentTarget>           targets;
        std::uint64_t                            operationId = 0;
        bool                                     releasing   = false;
        bahamut::ipc::IncomingReservation        reservation;
    };

    void                            QueueRecruitmentDecision(const WorldRecruitmentWork& work);
    void                            SweepRecruitmentDecisions();
    bool                            RecruitmentScopesMatch(const RecruitmentDecision& decision) const;
    void                            FinishRecruitmentDecision(RecruitmentDecision& decision, bool accept, bool posterRestricted = false, bool applicantRestricted = false);
    [[nodiscard]] RecruitmentTime   RecruitmentNow() const;
    std::deque<RecruitmentDecision> recruitmentDecisions_;
    std::uint64_t                   nextRecruitmentOperationId_ = 1;
    bool                            stopping_                   = false;

    struct PendingPlayerSearch
    {
        std::uint64_t                                             queryId         = 0;
        std::uint64_t                                             worldGeneration = 0;
        std::uint64_t                                             startedMillis   = 0;
        bahamut::ipc::Ipp                                         requester;
        bahamut::ipc::SocialPresenceResult                        reply;
        std::unordered_set<bahamut::ipc::Ipp>                     waiting;
        std::unordered_map<std::uint32_t, std::uint64_t>          candidateGenerations;
        bahamut::ipc::IpcScope                                    scope;
        std::unordered_map<std::uint32_t, bahamut::ipc::IpcScope> candidateScopes;
        std::map<bahamut::ipc::Ipp, bahamut::ipc::IpcScope>       waitingScopes;
    };

    std::unordered_map<std::uint32_t, PendingPlayerSearch> playerSearches_;
    std::uint64_t                                          nextPlayerSearchQueryId_ = 1;
    std::uint64_t                                          currentMillis_           = 0;

    bahamut::ipc::Channel                                channel_;
    bahamut::ipc::IpcPeer                                peers_;
    WorldIpcContext*                                     context_ = nullptr;
    std::unordered_map<bahamut::ipc::Ipp, std::uint64_t> lastSeenMillis_;
    std::unordered_set<bahamut::ipc::Ipp>                deadEndpoints_;
    std::unordered_set<bahamut::ipc::Ipp>                recoveringEndpoints_;
    std::optional<std::uint64_t>                         lastHeartbeatSentMillis_;
    bahamut::ipc::AdmissionId                            worldIncarnation_;
    // Endpoints that have heard worldIncarnation_ in a heartbeat.
    std::unordered_set<bahamut::ipc::Ipp>                                                   identifiedEndpoints_;
    std::map<bahamut::ipc::Ipp, bahamut::ipc::PeerNonce>                                    associations_;
    std::unordered_map<std::uint32_t, std::pair<bahamut::ipc::Ipp, bahamut::ipc::IpcScope>> sessionScopes_;
    std::vector<std::pair<bahamut::ipc::Ipp, bahamut::ipc::IpcScope>>                       retiringSessionScopes_;
    const bahamut::ipc::IpcScope*                                                           dispatchScope_       = nullptr;
    bahamut::ipc::IncomingReservation*                                                      dispatchReservation_ = nullptr;

    struct HeldRequest
    {
        bahamut::ipc::Ipp            peer;
        bahamut::ipc::IpcScope       scope;
        bahamut::ipc::MessageType    type{};
        bool                         owesReply = false;
        std::optional<std::uint64_t> worldPartyGroupId;
        bool                         worldPartyGroupInitialized = false;
    };

    std::vector<HeldRequest>                                          heldRequests_;
    std::vector<std::pair<bahamut::ipc::Ipp, bahamut::ipc::IpcScope>> discardedSessionScopes_;
    void                                                              ReleaseSessionAdmission(WorldIpcContext& context, const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcScope& scope);
};

} // namespace bahamut::world
