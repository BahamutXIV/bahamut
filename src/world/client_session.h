#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "group/group_relation_manager.h"
#include "group/party_manager.h"
#include "group/retainer_group_manager.h"
#include "group/world_group_id_allocator.h"
#include "ipc.h"
#include "linkshell/linkshell_manager.h"
#include "protocol/base_packet.h"
#include "protocol/game/c2s/0x00c8_tell.h"
#include "protocol/game/c2s/0x00c9_party_chat.h"
#include "protocol/game/c2s/0x0133_group_work_update.h"
#include "protocol/sub_packet.h"
#include "route/route_table.h"
#include "route/session_handoff.h"

namespace bahamut::world
{

class WorldClientSessionRegistry;

enum class WorldClientChannel
{
    Zone,
    Chat
};

// Bind drains to the session id the session-ID frame established, never a later packet id.
struct WorldPeerChannel
{
    WorldClientChannel channel              = WorldClientChannel::Zone;
    std::uint32_t      ownedSessionId       = 0;
    std::uint32_t      admissionCredential  = 0;
    std::uint64_t      connectionGeneration = 0;
};

// A stalled session releases its character this long after its last client
// packet, even when its final save failed.
inline constexpr std::chrono::seconds kStalledSessionRelease{ 60 };

struct WorldAdmissionConfig
{
    bool          required             = false;
    bool          resolveCharacterZone = false;
    std::uint16_t serverId             = 0;
    // Each new zone registration claims chara_sessions; session end removes it.
    bool claimCharacterSessions = false;
    // A zone login is refused while its routed Map has no established IPC association.
    bool requireEstablishedMap = false;
};

enum class WorldClientSessionError
{
    None,
    InvalidPacket,
    UnsupportedConnectionType,
    MissingRoute,
    AdmissionRejected,
    AdmissionThrottled,
    RepositoryFailure,
    AlreadyActive,
    MapUnavailable
};

enum class WorldClientSessionAction
{
    None,
    SessionStarted,
    WaitingForSave
};

enum class WorldClientSendIntent
{
    SessionReady,
    WorldHandshake
};

enum class WorldBackendSessionError
{
    None,
    InvalidPacket,
    UnsupportedPacket,
    MissingSession,
    MissingRoute,
    SessionMismatch,
    RepositoryFailure
};

enum class WorldBackendSessionAction
{
    None,
    SessionBeginConfirmed,
    SendSessionBegin,
    SendSessionEnd,
    SameEndpointZoneChange,
    LogoutComplete,
    PartyInviteDispatched,
    PartyInviteResultHandled,
    PartyRecruitmentJoinRefused,
    PartyLeaderPromoted,
    PartyMemberOusted,
    PartyLeft,
    PartyDisbanded,
    TradeRelationCreated,
    TradeRelationCanceled,
    TradeRelationAccepted,
    LinkshellCreateHandled,
    LinkshellCrestChanged,
    LinkshellDeleted,
    LinkshellActiveChanged,
    LinkshellMemberLeft,
    LinkshellMemberKicked,
    LinkshellRankChanged,
    LinkshellInviteDispatched,
    LinkshellInviteResultHandled,
    LinkshellInviteCanceled,
    WorldGroupInitialized,
    PartyChatRelayed,
    PlayerLinkshellChatRelayed,
    TellRelayed,
    TellRejected
};

enum class WorldLoginReplayError
{
    None,
    MissingSession,
    MissingRoute,
    InvalidPacket,
    RepositoryFailure
};

struct WorldClientPacketSend
{
    std::uint32_t       targetSessionId = 0;
    protocol::SubPacket packet;
    WorldClientChannel  targetChannel = WorldClientChannel::Zone;

    struct SelectedGroupAuthorization
    {
        enum class Kind
        {
            Party,
            PlayerLinkshell
        };

        Kind                         kind                 = Kind::Party;
        std::uint64_t                groupId              = 0;
        std::uint64_t                membershipGeneration = 0;
        std::uint32_t                entryToken           = 0;
        std::uint32_t                targetSessionId      = 0;
        WorldClientChannel           targetChannel        = WorldClientChannel::Chat;
        std::uint64_t                sessionGeneration    = 0;
        std::optional<std::uint32_t> linkshellSlot;
    };

    std::optional<SelectedGroupAuthorization> selectedGroupAuthorization;

    struct TellAuthorization
    {
        std::uint32_t senderSessionId     = 0;
        std::uint64_t senderGeneration    = 0;
        std::uint64_t recipientGeneration = 0;
    };

    std::optional<TellAuthorization> tellAuthorization;
    bahamut::ipc::IpcScope           scope;
};

struct WorldSelectedGroupChatRecipient
{
    std::uint32_t                                           sessionId  = 0;
    std::uint32_t                                           entryToken = 0;
    std::uint64_t                                           groupId    = 0;
    WorldClientPacketSend::SelectedGroupAuthorization::Kind groupKind =
        WorldClientPacketSend::SelectedGroupAuthorization::Kind::Party;
    std::uint64_t                membershipGeneration = 0;
    WorldClientChannel           targetChannel        = WorldClientChannel::Chat;
    std::uint64_t                sessionGeneration    = 0;
    std::optional<std::uint32_t> linkshellSlot;
    bahamut::ipc::IpcScope       scope;
};

[[nodiscard]] std::optional<std::vector<WorldClientPacketSend>>
BuildWorldSelectedGroupChatSends(
    std::string_view                                 senderName,
    std::string_view                                 message,
    std::span<const WorldSelectedGroupChatRecipient> recipients,
    std::uint32_t                                    senderActorId = 0);

[[nodiscard]] bool IsWorldClientPacketSendAuthorized(
    const WorldClientPacketSend&      send,
    const WorldClientSessionRegistry& registry);

struct WorldClientSessionPlan
{
    WorldClientSessionAction           action    = WorldClientSessionAction::None;
    WorldClientSessionError            error     = WorldClientSessionError::None;
    WorldClientChannel                 channel   = WorldClientChannel::Zone;
    std::uint32_t                      sessionId = 0;
    std::vector<WorldClientSendIntent> clientSends;
    std::optional<BackendSend>         backendSend;
    std::uint32_t                      admissionCredential  = 0;
    std::uint64_t                      connectionGeneration = 0;
    std::vector<BackendSend>           backendSends;
    std::vector<WorldClientPacketSend> clientPacketSends;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldRecruitmentWork
{
    std::uint32_t                           actorId           = 0;
    bool                                    finalJoin         = false;
    bool                                    contentRestricted = false;
    protocol::map::RecruitingAcceptedPacket acceptance;
    std::string                             recruiterName;
    std::optional<WorldPartyInviteRelation> partyInvite;
    std::uint64_t                           partyInviterGeneration = 0;
    RecruitmentTime                         partyInviteExpires;
};

struct WorldBackendSessionPlan
{
    WorldBackendSessionAction           action    = WorldBackendSessionAction::None;
    WorldBackendSessionError            error     = WorldBackendSessionError::None;
    std::uint32_t                       sessionId = 0;
    std::optional<BackendSend>          backendSend;
    std::vector<BackendSend>            backendSends;
    std::vector<WorldClientPacketSend>  clientPacketSends;
    std::optional<WorldRecruitmentWork> recruitmentWork;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldLoginReplayPlan
{
    WorldLoginReplayError              error     = WorldLoginReplayError::None;
    std::uint32_t                      sessionId = 0;
    std::vector<WorldClientPacketSend> clientPacketSends;
    std::vector<BackendSend>           backendSends;

    [[nodiscard]] bool Succeeded() const;
};

class WorldClientSessionRegistry
{
public:
    void                                  BindIpcAssociation(const ZoneEndpoint& endpoint, const bahamut::ipc::PeerNonce& incarnation);
    void                                  CloseIpcAssociation(const ZoneEndpoint& endpoint, const bahamut::ipc::PeerNonce& incarnation);
    [[nodiscard]] bahamut::ipc::IpcScope  CaptureIpcPeerScope(const ZoneEndpoint& endpoint) const;
    [[nodiscard]] bahamut::ipc::IpcScope  CaptureIpcScope(std::uint32_t sessionId) const;
    [[nodiscard]] bool                    MatchesIpcScope(const bahamut::ipc::IpcScope& scope, bool allowRetiring = false) const;
    [[nodiscard]] const WorldSession*     GetIpcSessionOwner(const bahamut::ipc::IpcScope& scope, bool allowRetiring = false) const;
    [[nodiscard]] WorldClientPacketSend   MakeClientPacketSend(std::uint32_t sessionId, protocol::SubPacket packet) const;
    void                                  NoteTradeRosterDeleteSerialized(std::uint32_t sessionId, std::uint64_t groupId);
    [[nodiscard]] WorldBackendSessionPlan ApplyScopedSessionBeginConfirm(const bahamut::ipc::IpcScope& scope, const bahamut::ipc::SessionBeginConfirm& message);

    // Tag requesting a live retainer group manager: the default constructor
    // leaves the manager null, and passing this tag opts the session into one.
    struct WithRetainerManager
    {
    };

    // Tag requesting a live linkshell manager, mirroring WithRetainerManager.
    struct WithLinkshellManager
    {
    };

    WorldClientSessionRegistry();
    explicit WorldClientSessionRegistry(WorldPartyManager::Now now);
    explicit WorldClientSessionRegistry(WorldAdmissionConfig admissionConfig);
    WorldClientSessionRegistry(WorldAdmissionConfig admissionConfig, WithLinkshellManager);
    explicit WorldClientSessionRegistry(WithLinkshellManager);
    explicit WorldClientSessionRegistry(WithRetainerManager);
    WorldClientSessionRegistry(WithLinkshellManager, WithRetainerManager);
    WorldClientSessionRegistry(WorldAdmissionConfig admissionConfig, WithLinkshellManager, WithRetainerManager);

    // Reports whether a fresh login must pass the all-map no-writer admission
    // barrier before World admits it: a fresh Pending airship claim or refund
    // after restart. An unset predicate or a false result admits the login
    // without the barrier.
    using AdmissionBarrierPredicate = std::function<bool(std::uint32_t sessionId)>;

    void SetAdmissionBarrierPredicate(AdmissionBarrierPredicate predicate);

    // Names this World process in barrier confirms and heartbeats.
    [[nodiscard]] const bahamut::ipc::AdmissionId& WorldIncarnation() const
    {
        return worldIncarnation_;
    }

    void SetWorldIncarnation(const bahamut::ipc::AdmissionId& incarnation)
    {
        worldIncarnation_ = incarnation;
    }

    // A Map that restarted honors none of the grants it issued before. Drop the
    // grants this World and its retiring owners hold for it so a later handoff
    // to it is normal, and reopen any barrier that counted its old boot. A
    // Begin that carried a dropped grant ahead of this first heartbeat was
    // refused there, so it is resent without the grant.
    [[nodiscard]] std::vector<BackendSend> ObserveMapIncarnation(const ZoneEndpoint& endpoint, const bahamut::ipc::AdmissionId& incarnation);

    // Ends every barrier whose admission deadline has passed and returns the
    // releases owed to Maps. Call it before dispatching late replies.
    [[nodiscard]] std::vector<BackendSend>      ExpireAdmissionBarriers(std::chrono::steady_clock::time_point now);
    [[nodiscard]] std::vector<BackendSend>      RetryAdmissionBarriers(std::chrono::steady_clock::time_point now);
    [[nodiscard]] std::vector<BackendSend>      RetryInitialAirshipReload(const RouteTable& routeTable, std::uint64_t nowMillis);
    [[nodiscard]] std::vector<BackendSend>      ApplyAdmissionChallenge(const ZoneEndpoint& endpoint, const bahamut::ipc::MapAdmissionChallenge& message);
    [[nodiscard]] std::vector<BackendSend>      ApplyAdmissionState(const ZoneEndpoint& endpoint, const bahamut::ipc::MapAdmissionState& message);
    [[nodiscard]] bahamut::ipc::AdmissionStatus AdmissionStatusFor(std::uint32_t sessionId, const ZoneEndpoint& endpoint) const;
    // A session admitted without the barrier holds no grant and its lifecycle
    // traffic carries none. A granted session accepts only its exact grant.
    [[nodiscard]] bool AuthorizeAdmissionTraffic(std::uint32_t sessionId, const ZoneEndpoint& endpoint, const bahamut::ipc::AdmissionStatus& admissionStatus) const;

    [[nodiscard]] bool                Contains(WorldClientChannel channel, std::uint32_t sessionId) const;
    [[nodiscard]] std::size_t         Count(WorldClientChannel channel) const;
    [[nodiscard]] const WorldSession* GetZoneSession(std::uint32_t sessionId) const;
    [[nodiscard]] const WorldSession* GetRetiringMapOwner(std::uint32_t sessionId) const;
    [[nodiscard]] bool                IsCurrentPeer(const WorldPeerChannel& identity) const;
    [[nodiscard]] bool                IsWaitingForSave(const WorldPeerChannel& identity) const;
    // Records a packet from a current, non-waiting client channel.
    void NoteClientPacket(const WorldPeerChannel& identity, std::chrono::steady_clock::time_point now);
    // Ended owners a stalled-session release superseded; they keep retrying End.
    [[nodiscard]] std::size_t            SupersededMapOwnerCount(std::uint32_t sessionId) const;
    void                                 CancelWaitingAdmission(const WorldPeerChannel& identity);
    [[nodiscard]] WorldClientSessionPlan ResumeWaitingAdmission(
        const WorldPeerChannel&               identity,
        const RouteTable&                     routeTable,
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    [[nodiscard]] std::vector<BackendSend> RetryRetiringMapOwners(
        const ZoneEndpoint&                   recoveredEndpoint,
        std::chrono::steady_clock::time_point now);
    // Distinct routes holding a failed-Begin cleanup owner, which retries even on a healthy map.
    [[nodiscard]] std::vector<ZoneEndpoint> PeriodicRetryRoutes() const;
    [[nodiscard]] std::vector<BackendSend>  RetryPeriodicRetiringMapOwners(
        const ZoneEndpoint&                   route,
        std::chrono::steady_clock::time_point now);
    void RestoreZoneAuthorizationState(
        std::uint32_t                                           sessionId,
        const std::optional<std::uint32_t>&                     partyEntryToken,
        const std::unordered_map<std::uint64_t, std::uint32_t>& playerLinkshellEntryTokens,
        const std::unordered_map<std::uint64_t, std::uint64_t>& playerLinkshellMembershipGenerations,
        const std::vector<std::uint64_t>&                       playerLinkshellSlots,
        std::uint64_t                                           partyMembershipGeneration,
        std::uint64_t                                           partyGroupId);
    [[nodiscard]] std::optional<WorldPartySnapshot>     GetPartySnapshot(std::uint32_t sessionId) const;
    [[nodiscard]] std::optional<WorldLinkshellSnapshot> GetLinkshellByName(std::string_view name) const;
    [[nodiscard]] std::optional<std::uint32_t>          GetPlayerLinkshellEntryToken(
        std::uint32_t sessionId,
        std::uint64_t groupId) const;
    [[nodiscard]] std::optional<std::uint32_t> GetPlayerLinkshellSlot(
        std::uint32_t sessionId,
        std::uint64_t groupId) const;
    [[nodiscard]] std::optional<std::uint64_t> GetPlayerLinkshellMembershipGeneration(
        std::uint32_t sessionId,
        std::uint64_t groupId) const;
    [[nodiscard]] std::optional<std::string> GetSessionName(std::uint32_t sessionId) const;
    [[nodiscard]] bool                       HasLinkshellManager() const noexcept;
    [[nodiscard]] bool                       HasRetainerManager() const noexcept;
    void                                     SetSessionName(std::uint32_t sessionId, std::string_view name);
    void                                     SetSessionActiveLinkshellState(
        std::uint32_t    sessionId,
        std::string_view name,
        std::uint64_t    groupId = 0);

    [[nodiscard]] WorldClientSessionPlan ApplySessionId(
        const protocol::SubPacket&      subPacket,
        protocol::ConnectionType        connectionType,
        std::uint32_t                   currentZoneId,
        const RouteTable&               routeTable,
        std::string_view                sourceAddress    = {},
        std::optional<WorldPeerChannel> existingIdentity = std::nullopt);

    // Remove presence immediately, but reserve the map owner until a successful
    // SessionEndConfirm matches its route, generation and destination.
    [[nodiscard]] WorldBackendSessionPlan ApplyClientDisconnect(std::uint32_t sessionId);

    // Peer-liveness query: every zone session currently routed to the given
    // map endpoint, for the world engine to tear down when that map goes
    // silent (ApplyClientDisconnect per id, then close the underlying peer
    // sockets).
    [[nodiscard]] std::vector<std::uint32_t> SessionIdsRoutedTo(const ZoneEndpoint& endpoint) const;

    // Typed map->world control entries, one per inbound message type (see
    // ipc_server.h HandleMessage_* for the boundary that calls these
    // directly).
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendSessionBeginConfirm(
        const bahamut::ipc::SessionBeginConfirm& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendSessionEndConfirm(
        const bahamut::ipc::SessionEndConfirm& message,
        const RouteTable&                      routeTable);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendWorldRequestZoneChange(
        const bahamut::ipc::WorldRequestZoneChange& message,
        const RouteTable&                           routeTable);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendPartyInvite(
        const bahamut::ipc::PartyInvite& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendSocialQuery(
        const bahamut::ipc::ClientPacketRelay& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendPartyModify(
        const bahamut::ipc::PartyModify& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendPartyLeave(
        const bahamut::ipc::PartyLeave& message);
    // A trust joins the leader's party as a member that is never a session.
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendTrustAdd(
        const bahamut::ipc::TrustAdd& message);
    // Removing a trust that is already gone succeeds without output.
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendTrustRemove(
        const bahamut::ipc::TrustRemove& message);
    // Reloads the owner's retainer roster group from the database and sends
    // the refreshed group to the client.
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendRetainerRosterChanged(
        const bahamut::ipc::RetainerRosterChanged& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendTradeOffer(
        const bahamut::ipc::TradeOffer& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendTradeCancel(
        const bahamut::ipc::TradeCancel& message);
    // Deletes the pending relation, sends both traders empty offer packages
    // and kicks TradeExecuteCommand on both clients.
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendTradeAccept(
        const bahamut::ipc::TradeAccept& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendGroupInviteResult(
        const bahamut::ipc::GroupInviteResult& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendCreateLinkshell(
        const bahamut::ipc::CreateLinkshell& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendModifyLinkshell(
        const bahamut::ipc::ModifyLinkshell& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendDeleteLinkshell(
        const bahamut::ipc::DeleteLinkshell& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendLinkshellChange(
        const bahamut::ipc::LinkshellChange& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendLinkshellInvite(
        const bahamut::ipc::LinkshellInvite& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendLinkshellInviteCancel(
        const bahamut::ipc::LinkshellInviteCancel& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendLinkshellLeave(
        const bahamut::ipc::LinkshellLeave& message);
    [[nodiscard]] WorldBackendSessionPlan ApplyBackendLinkshellRankChange(
        const bahamut::ipc::LinkshellRankChange& message);

    [[nodiscard]] WorldBackendSessionPlan BuildWorldGroupWorkUpdatePlan(
        std::uint32_t                               sessionId,
        const protocol::map::GroupWorkUpdatePacket& packet) const;
    [[nodiscard]] WorldBackendSessionPlan BuildSelectedGroupChatPlan(
        std::uint32_t                                          sessionId,
        const protocol::world::SelectedGroupChatMessagePacket& packet) const;
    // Delivers to the named online target only. An offline or blocking target
    // answers the sender with one system error line.
    [[nodiscard]] WorldBackendSessionPlan BuildTellPlan(
        std::uint32_t                             sessionId,
        const protocol::world::TellMessagePacket& packet) const;
    // Loads the target's blacklist at each tell authorization boundary.
    [[nodiscard]] bool                         IsTellDeliveryAuthorized(const WorldClientPacketSend& send) const;
    [[nodiscard]] WorldBackendSessionPlan      BuildSocialPresencePlan(const bahamut::ipc::SocialPresenceRequest& message) const;
    [[nodiscard]] std::optional<std::uint32_t> FindOnlineSessionByName(std::string_view name) const;
    [[nodiscard]] bool                         IsBlacklistedBy(
        std::uint32_t    ownerSessionId,
        std::string_view name,
        std::uint32_t    targetCharacterId = 0) const;
    [[nodiscard]] bool IsPlayerLinkshellChatDeliveryAuthorized(
        std::uint32_t sessionId,
        std::uint64_t groupId,
        std::uint32_t entryToken,
        std::uint64_t membershipGeneration) const;
    [[nodiscard]] WorldLoginReplayPlan BuildLoginReplayPlan(
        std::uint32_t              sessionId,
        const protocol::SubPacket& loginSubPacket);

private:
    friend class IpcServer;
    friend struct WorldClientSessionRegistryTestAccess;
    [[nodiscard]] WorldRecruitmentPreparation PrepareRecruitmentDecision(const WorldRecruitmentWork& work, RecruitmentTime now);
    [[nodiscard]] WorldBackendSessionPlan     CompleteRecruitmentDecision(
        const WorldRecruitmentCandidate& candidate, bool accept, bool posterRestricted, bool applicantRestricted, RecruitmentTime now, const bahamut::ipc::IpcScope& applicantScope);
    std::vector<std::pair<ZoneEndpoint, bahamut::ipc::PeerNonce>> ipcAssociations_;

    struct AdmissionBarrierMember
    {
        ZoneEndpoint                                      endpoint;
        bahamut::ipc::AdmissionId                         incarnation;
        bahamut::ipc::AdmissionId                         challenge;
        bahamut::ipc::AdmissionId                         grant;
        bool                                              accepted = false;
        bool                                              ready    = false;
        std::vector<bahamut::ipc::WorldRequestZoneChange> publishedRequests;
        bahamut::ipc::IpcScope                            scope;
    };

    // One per waiting admission that needs the barrier. It lives no longer than
    // that admission's deadline.
    struct AdmissionBarrier
    {
        bahamut::ipc::AdmissionId             id;
        std::vector<AdmissionBarrierMember>   members;
        std::chrono::steady_clock::time_point nextRetry{};
        std::chrono::steady_clock::time_point deadline{};
        bool                                  complete = false;
    };

    void StartAdmissionBarrier(std::uint32_t sessionId, const RouteTable& routeTable, std::chrono::steady_clock::time_point deadline);
    // Ends a barrier that did not admit. Maps that answered it learn so with the
    // next expiry or retry pass.
    void ReleaseAdmissionBarrier(std::uint32_t sessionId);

    std::vector<BackendSend> pendingBarrierReleases_;

    [[nodiscard]] static bahamut::ipc::AdmissionId NewWorldIncarnation();
    bahamut::ipc::AdmissionId                      worldIncarnation_ = NewWorldIncarnation();

    AdmissionBarrierPredicate                           admissionBarrierPredicate_;
    std::unordered_map<std::uint32_t, AdmissionBarrier> admissionBarriers_;

    struct WaitingAdmission
    {
        WorldPeerChannel                      identity;
        protocol::SubPacket                   sessionFrame;
        std::uint32_t                         zoneId = 0;
        std::chrono::steady_clock::time_point deadline;
        bool                                  barrierRequired = false;
    };

    struct RetiringMapOwner
    {
        WorldSession                          session;
        bahamut::ipc::ZoneTransferDestination destination;
        std::chrono::steady_clock::time_point nextEndRetry;
        // Set for the failed-Begin cleanup and every superseded owner. A normal disconnect
        // owner may hold a dirty position save that a repeated End would discard, so it
        // retries on recovery only.
        bool periodicRetry = false;
        // Last client packet plus kStalledSessionRelease.
        std::chrono::steady_clock::time_point releaseAt{};
    };

    [[nodiscard]] std::optional<BackendSend> RetryRetiringMapOwner(
        std::uint32_t                         sessionId,
        std::chrono::steady_clock::time_point now);
    [[nodiscard]] static std::optional<BackendSend> BuildRetiringMapOwnerEnd(
        std::uint32_t                         sessionId,
        RetiringMapOwner&                     owner,
        std::chrono::steady_clock::time_point now);
    // Past its release time, the retiring owner stops gating admission and its End keeps
    // retrying; the replacement's session key rejects whatever it still holds.
    void                      ReleaseStalledMapOwner(std::uint32_t sessionId, std::chrono::steady_clock::time_point now);
    [[nodiscard]] static bool ConfirmsRetiringMapOwner(const RetiringMapOwner& owner, const bahamut::ipc::SessionEndConfirm& message);

    std::unordered_map<std::uint32_t, WaitingAdmission> waitingAdmissions_;
    std::unordered_map<std::uint32_t, RetiringMapOwner> retiringMapOwners_;
    std::vector<RetiringMapOwner>                       supersededMapOwners_;
    std::unordered_map<std::uint32_t, std::uint64_t>    zonePeerGenerations_;
    std::unordered_map<std::uint32_t, std::uint32_t>    chatCredentials_;
    std::uint64_t                                       nextConnectionGeneration_ = 1;

    struct AdmissionFailureWindow
    {
        std::chrono::steady_clock::time_point startedAt;
        std::uint32_t                         failures = 0;
    };

    [[nodiscard]] bool AdmissionThrottled(std::string_view sourceAddress);
    void               RecordAdmissionFailure(std::string_view sourceAddress);
    void               ClearAdmissionFailures(std::string_view sourceAddress);

    WorldAdmissionConfig                                    admissionConfig_;
    std::unordered_map<std::string, AdmissionFailureWindow> admissionFailures_;
    // Operation None publishes presence snapshots without invitation or join text.
    [[nodiscard]] WorldBackendSessionPlan BuildPartyBackendPlan(
        std::uint32_t           sessionId,
        const WorldPartyResult& partyResult,
        RecruitmentTime         now = std::chrono::steady_clock::now());
    [[nodiscard]] WorldBackendSessionError AppendRecruitmentStateResets(
        WorldBackendSessionPlan& plan, RecruitmentTime now = std::chrono::steady_clock::now(), std::uint32_t excludedActorId = 0);
    [[nodiscard]] WorldBackendSessionPlan BuildLinkshellCreateResultPlan(
        std::uint32_t       sessionId,
        const WorldSession& session,
        std::int32_t        resultCode,
        std::uint64_t       operationId,
        std::uint64_t       sessionGeneration) const;
    [[nodiscard]] WorldBackendSessionPlan BuildLinkshellInvitePlan(
        std::uint32_t                        sessionId,
        const bahamut::ipc::LinkshellInvite& packet);
    [[nodiscard]] WorldBackendSessionPlan BuildLinkshellInviteResultPlan(
        std::uint32_t sessionId,
        std::uint32_t resultCode);
    [[nodiscard]] WorldBackendSessionPlan BuildLinkshellInviteCancelPlan(std::uint32_t sessionId);
    // Sends both cancel texts, then deletes the relation and its client groups.
    [[nodiscard]] WorldBackendSessionError AppendLinkshellInviteRelationCancel(
        WorldBackendSessionPlan&          plan,
        const WorldGroupRelationSnapshot& relation);
    [[nodiscard]] WorldBackendSessionError AppendPartyInviteRelationOffer(
        WorldBackendSessionPlan&        plan,
        const WorldPartyInviteRelation& relation) const;
    [[nodiscard]] WorldBackendSessionError AppendPartyInviteRelationDelete(
        WorldBackendSessionPlan&        plan,
        const WorldPartyInviteRelation& relation) const;
    [[nodiscard]] WorldBackendSessionError AppendTradeRelationDelete(
        WorldBackendSessionPlan&          plan,
        const WorldGroupRelationSnapshot& relation);
    void ReleaseDepartingTradeRelation(WorldBackendSessionPlan& plan, std::uint32_t sessionId);
    // Online means a live zone session in this registry.
    [[nodiscard]] std::function<bool(std::uint32_t)> IsOnlinePredicate() const;
    // Captures what a departing session leaves behind, then erases it and
    // appends the client sends its remaining peers need.
    void                                   EraseDepartingSession(WorldBackendSessionPlan& plan, std::uint32_t sessionId);
    [[nodiscard]] WorldBackendSessionError AppendPlayerLinkshellSlotRefresh(
        WorldBackendSessionPlan& plan,
        std::uint32_t            targetSessionId,
        std::uint64_t            removedGroupId);
    [[nodiscard]] WorldBackendSessionError AppendLinkshellPresenceRefresh(
        WorldBackendSessionPlan&       plan,
        std::span<const std::uint64_t> linkshellGroupIds);

    std::unordered_map<std::uint32_t, WorldSession>  zoneSessions_;
    std::uint64_t                                    nextRegistrationGeneration_ = 1;
    std::unordered_map<std::uint32_t, std::uint64_t> chatSessions_;
    std::shared_ptr<WorldGroupIdAllocator>           groupIdAllocator_;
    WorldPartyManager                                partyManager_;
    std::unique_ptr<WorldLinkshellManager>           linkshellManager_;
    WorldGroupRelationManager                        linkshellRelationManager_;
    WorldGroupRelationManager                        tradeRelationManager_;
    std::uint64_t                                    nextPlayerLinkshellMembershipGeneration_ = 1;
    std::unique_ptr<WorldRetainerGroupManager>       retainerGroupManager_;
};

} // namespace bahamut::world
