#pragma once

// Service boundary contracts: docs/server/ipc-and-listeners.md.

#include "ipc.h"
#include "ipc/ipc_liveness.h"
#include "ipc/ipc_peer.h"
#include "ipp.h"
#include "protocol/sub_packet.h"
#include "zmq/channel.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

class MapRuntime;
struct MapRuntimeResult;

class IpcClient final
{
public:
    IpcClient(
        MapRuntime&                        runtime,
        bahamut::ipc::Channel              channel,
        bahamut::crypto::IpcNonceGenerator nonces = {});

    // Dispatch preserves the envelope scope and returns true only for authorized traffic.
    using EnvelopeDispatch = std::function<bool(const bahamut::ipc::Ipp&, const bahamut::ipc::IpcEnvelope&)>;
    bool BindAssociation(const bahamut::ipc::IpcPeer& peers, const bahamut::ipc::Ipp& peer);
    bool BindSession(const bahamut::ipc::IpcScope& scope);
    // A deferred frame transfers its incoming budget ownership with reservation.
    bool ProcessValidatedEnvelope(bahamut::ipc::IpcPeer& peers, const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope, std::uint64_t nowMillis, const EnvelopeDispatch& dispatch, bahamut::ipc::IncomingReservation reservation = {});
    // Typed callback for ProcessValidatedEnvelope, after its association and attachment checks.
    bool DispatchScopedEnvelope(const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope);
    // Retry on the owner cadence until all captured Ends and position saves settle.
    bool CloseAssociation(bahamut::ipc::IpcPeer& peers, const bahamut::ipc::IpcFault& fault);
    void CheckAssociationTimeout(bahamut::ipc::IpcPeer& peers, std::uint64_t nowMillis);

    void               PumpIncoming(std::uint64_t nowMillis = bahamut::ipc::SteadyMillisecondsNow());
    [[nodiscard]] bool GameplayHeld() const noexcept;
    // Only a recruitment decision pauses the Map's own polls; a paused peer does not.
    [[nodiscard]] bool PollsHeld() const noexcept;
    [[nodiscard]] bool GameplayResuming() const noexcept;
    // Drains a bounded state prefix, then one gameplay frame and the due polls.
    void ResumeGameplayTurn(const std::function<void()>& polls);
    void PauseGameplay();

    void HandleMessage_MapAdmissionQuery(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionQuery& message);
    void HandleMessage_MapAdmissionChallenge(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionChallenge& message);
    void HandleMessage_MapAdmissionConfirm(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionConfirm& message);
    void HandleMessage_MapAdmissionState(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionState& message);
    void HandleMessage_MapAdmissionClosePublished(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionClosePublished& message);
    void HandleMessage_MapAdmissionRelease(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionRelease& message);

    // An endpoint remains in boot grace until its first message arrives.
    void TickPeerLiveness(std::uint64_t nowMillis);
    // Sends every zoned-in session's queued tick output now instead of with its next client packet.
    void PushPendingSends();

    void HandleMessage_SessionBegin(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::SessionBegin& message);
    void HandleMessage_SessionEnd(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::SessionEnd& message);
    void HandleMessage_PartySync(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::PartySync& message);
    void HandleMessage_TradeSync(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::TradeSync& message);
    void HandleMessage_MapDrainPendingSends(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::MapDrainPendingSends& message);
    void HandleMessage_WorldError(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::WorldError& message);
    void HandleMessage_LinkshellResult(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::LinkshellResult& message);
    void HandleMessage_LinkshellPlate(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::LinkshellPlate& message);
    // SessionLinkDead and Heartbeat are fire and forget.
    void HandleMessage_SessionLinkDead(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::SessionLinkDead& message);

    void HandleMessage_ClientPacketRelay(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::ClientPacketRelay& message);

    void HandleMessage_Heartbeat(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::Heartbeat& message);

    // Map drops world-bound message types received from world.
    void HandleMessage_EmptyStruct(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::EmptyStruct& message);
    void HandleMessage_SessionBeginConfirm(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::SessionBeginConfirm& message);
    void HandleMessage_SessionEndConfirm(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::SessionEndConfirm& message);
    void HandleMessage_WorldRequestZoneChange(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::WorldRequestZoneChange& message);
    void HandleMessage_PartyInvite(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::PartyInvite& message);
    void HandleMessage_TradeOffer(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::TradeOffer& message);
    void HandleMessage_TradeCancel(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::TradeCancel& message);
    void HandleMessage_TradeAccept(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::TradeAccept& message);
    void HandleMessage_PartyModify(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::PartyModify& message);
    void HandleMessage_PartyLeave(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::PartyLeave& message);
    void HandleMessage_TrustAdd(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::TrustAdd& message);
    void HandleMessage_TrustRemove(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::TrustRemove& message);
    void HandleMessage_GroupInviteResult(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::GroupInviteResult& message);
    void HandleMessage_CreateLinkshell(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::CreateLinkshell& message);
    void HandleMessage_ModifyLinkshell(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::ModifyLinkshell& message);
    void HandleMessage_DeleteLinkshell(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::DeleteLinkshell& message);
    void HandleMessage_LinkshellChange(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::LinkshellChange& message);
    void HandleMessage_LinkshellInvite(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::LinkshellInvite& message);
    void HandleMessage_LinkshellInviteCancel(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::LinkshellInviteCancel& message);
    void HandleMessage_LinkshellLeave(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::LinkshellLeave& message);
    void HandleMessage_LinkshellRankChange(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::LinkshellRankChange& message);
    void HandleMessage_ClientBoundPackets(const bahamut::ipc::Ipp& worldIpp, const bahamut::ipc::ClientBoundPackets& message);
    void HandleMessage_SocialPresenceRequest(const bahamut::ipc::Ipp&, const bahamut::ipc::SocialPresenceRequest& message);
    void HandleMessage_SocialPresenceResult(const bahamut::ipc::Ipp&, const bahamut::ipc::SocialPresenceResult& message);
    void HandleMessage_SocialBlacklistChanged(const bahamut::ipc::Ipp&, const bahamut::ipc::SocialBlacklistChanged& message);
    void HandleMessage_RetainerRosterChanged(const bahamut::ipc::Ipp&, const bahamut::ipc::RetainerRosterChanged& message);
    void HandleUnknownMessage(const bahamut::ipc::Ipp& worldIpp, std::span<const std::uint8_t> message);

private:
    void HandleRecruitmentStatus(const bahamut::ipc::RecruitmentStatusCommand& command);
    bool DeferRuntimeEnvelope(const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcEnvelope& envelope, bahamut::ipc::IncomingReservation& reservation);
    bool ReplayDeferred(bool state);
    bool SettleGameplayFault();
    void PublishCaptured(const bahamut::ipc::IpcScope& scope, const bahamut::ipc::AnyMessage& message);
    void SendBackendMessage(const bahamut::ipc::AnyMessage& message);
    // clientSends is the result's ordered client-bound packets (OrderedClientSends).
    void SendScopedResult(std::uint32_t sessionId, MapRuntimeResult processed, std::vector<bahamut::protocol::SubPacket> clientSends, bool unsolicited);
    void ProcessClientPacketStream(std::uint32_t sessionId, std::span<const std::uint8_t> bytes);

    // Preserves runtime client sends even when the runtime reports failure.
    void SendProcessedResult(std::uint32_t sessionId, MapRuntimeResult processed, bool unsolicited = false);

    // Every handled request emits one client-bound envelope.
    void SendClientBoundEnvelope(std::uint32_t sessionId, std::vector<std::uint8_t> stream, bool unsolicited = false);

    MapRuntime&           runtime_;
    bahamut::ipc::Channel channel_;
    bahamut::ipc::IpcPeer peers_;
    // The configured World association, independent of the Dealer's routing identity.
    bahamut::ipc::Ipp worldIpp_;
    // Empty liveness times represent boot grace.
    std::optional<std::uint64_t>           lastWorldMessageMillis_;
    std::optional<std::uint64_t>           lastHeartbeatSentMillis_;
    std::optional<bahamut::ipc::PeerNonce> association_;
    std::optional<bahamut::ipc::PeerNonce> retiringAssociation_;
    bool                                   closeRetryPending_ = false;
    std::uint32_t                          closurePasses_     = 0;

    struct SessionBinding
    {
        bahamut::ipc::IpcScope                           scope;
        bahamut::ipc::SessionEnd                         end;
        std::optional<bahamut::ipc::SessionBegin>        begin;
        std::optional<bahamut::ipc::SessionBeginConfirm> beginOutcome;
        bool                                             active = true;
    };

    std::unordered_map<std::uint32_t, SessionBinding> sessionScopes_;

    struct RetainedSessionEnd
    {
        bahamut::ipc::IpcScope   scope;
        bahamut::ipc::SessionEnd message;
    };

    std::vector<RetainedSessionEnd>                           retainedSessionEnds_;
    std::unordered_map<std::uint32_t, bahamut::ipc::IpcScope> sessionHighWater_;
    std::optional<bahamut::ipc::IpcScope>                     requestScope_;

    struct DeferredEnvelope
    {
        bahamut::ipc::Ipp                 peer;
        bahamut::ipc::IpcEnvelope         envelope;
        std::uint64_t                     localGeneration = 0;
        bahamut::ipc::IncomingReservation reservation;
    };

    std::deque<DeferredEnvelope>                          deferredState_;
    std::deque<DeferredEnvelope>                          deferredGameplay_;
    std::optional<bahamut::ipc::RecruitmentStatusCommand> recruitmentCommand_;
    std::optional<bahamut::ipc::RecruitmentStatusResult>  recruitmentResult_;
    std::uint64_t                                         completedRecruitmentId_ = 0;
    bool                                                  recruitmentResuming_    = false;
    bool                                                  replayingDeferred_      = false;
    bool                                                  gameplayPaused_         = false;
    bahamut::ipc::IpcPeer*                                dispatchPeers_          = nullptr;
    std::uint64_t                                         dispatchNowMillis_      = 0;
};

} // namespace bahamut::map
