#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "crypto/world_session_key.h"
#include "ipc.h"
#include "ipc/ipc_envelope.h"
#include "protocol/sub_packet.h"
#include "route_table.h"
#include "zone/zone_record.h"

namespace bahamut::world
{

enum class SessionHandoffError
{
    None,
    MissingRoute,
    MissingCurrentRoute,
    SessionMismatch,
    AirshipRefused,
    AirshipRejected,
    RequestBusy,
    IdentityExhausted
};

enum class SessionHandoffAction
{
    None,
    SendSessionBegin,
    SendSessionEnd,
    LogoutComplete
};

struct WorldSession
{
    struct MapGrant
    {
        ZoneEndpoint                  endpoint;
        bahamut::ipc::AdmissionStatus admissionStatus;
        // Names the grant to its Map when this session ends without using it.
        bahamut::ipc::AdmissionId barrier;
        bahamut::ipc::IpcScope    scope;
    };

    std::uint32_t                                    sessionId     = 0;
    std::uint32_t                                    currentZoneId = 0;
    std::optional<ZoneEndpoint>                      currentRoute;
    std::optional<ZoneEndpoint>                      pendingRoute;
    std::string                                      activeLinkshellName;
    std::uint64_t                                    activeLinkshellGroupId = 0;
    std::uint16_t                                    activeLinkshellCrest   = 0;
    std::uint64_t                                    partyGroupId           = 0;
    std::optional<std::uint32_t>                     partyEntryToken;
    std::uint64_t                                    partyMembershipGeneration = 0;
    std::unordered_map<std::uint64_t, std::uint32_t> playerLinkshellEntryTokens;
    std::unordered_map<std::uint64_t, std::uint64_t> playerLinkshellMembershipGenerations;
    std::vector<std::uint64_t>                       playerLinkshellSlots;
    // Accepted Trade rosters whose deletion has yet to be serialized for this registration.
    std::vector<std::uint64_t>                          pendingTradeRosterDeletes;
    std::uint64_t                                       registrationGeneration = 0;
    bahamut::ipc::ZoneTransferDestination               pendingEndDestination;
    bahamut::ipc::ZoneRequestId                         currentZoneRequestId{};
    std::optional<bahamut::ipc::WorldRequestZoneChange> pendingZoneRequest;
    std::optional<bahamut::ipc::WorldRequestZoneChange> arrivingZoneRequest;
    std::optional<ZoneEndpoint>                         zoneRequestSource;

    struct TerminalZoneRequest
    {
        bahamut::ipc::WorldRequestZoneChange request;
        ZoneEndpoint                         source;
        std::uint32_t                        errorCode = 0;
        bahamut::ipc::IpcScope               scope;
    };

    std::vector<TerminalZoneRequest> terminalZoneRequests;
    // Airship context from the accepted request until the active End confirms,
    // then arriving until the destination confirms its Begin.
    bahamut::ipc::AirshipTransferContext pendingAirshipTransfer{};
    bahamut::ipc::AirshipTransferContext arrivingAirshipTransfer{};
    // Retained with this World owner so delayed rejections cannot race an accepted resend.
    // Bounded; a full list refuses every further airship context.
    std::vector<bahamut::ipc::AirshipTransferContext> rejectedAirshipTransfers;
    std::vector<MapGrant>                             mapGrants;
    bool                                              initialLoginPending        = false;
    bool                                              freshAirshipReload         = false;
    std::uint64_t                                     initialReloadRetryAtMillis = 0;
    std::optional<protocol::SubPacket>                pendingLoginControl;
    // The latest packet on either current client channel; it starts the stalled-session release.
    std::chrono::steady_clock::time_point lastClientPacket{};
    // This registration's chara_sessions key, removed with a key match when it ends.
    crypto::CharacterSessionKey                                   sessionKey{};
    std::vector<std::pair<ZoneEndpoint, bahamut::ipc::PeerNonce>> ipcAssociations;
    bahamut::ipc::IpcScope                                        attachmentScope;
    std::uint64_t                                                 nextAttachmentGeneration = 1;
    bool                                                          attachmentConfirmed      = false;
    bahamut::ipc::IpcScope                                        zoneRequestSourceScope;
};

struct BackendSend
{
    ZoneEndpoint             target;
    bahamut::ipc::AnyMessage message;
    bahamut::ipc::IpcScope   scope;
    bool                     suppressReply = false;
};

[[nodiscard]] bahamut::ipc::IpcScope CaptureSessionScope(const WorldSession& session, const ZoneEndpoint& target);
[[nodiscard]] bahamut::ipc::IpcScope CapturePeerScope(const WorldSession& session, const ZoneEndpoint& target);

// The grant World holds for the endpoint, or an empty admission status when the
// session was admitted without the all-map admission barrier.
[[nodiscard]] bahamut::ipc::AdmissionStatus GrantFor(const WorldSession& session, const ZoneEndpoint& endpoint);

// Releases every barrier grant of an ending session. A Map keeps a grant that
// a session already used, so only unused grants stop holding the character.
[[nodiscard]] std::vector<BackendSend> GrantReleasesFor(const WorldSession& session);

struct SessionHandoffPlan
{
    SessionHandoffAction       action = SessionHandoffAction::None;
    SessionHandoffError        error  = SessionHandoffError::None;
    std::optional<BackendSend> send;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SessionHandoffPlan PlanInitialSessionBegin(
    WorldSession&     session,
    const RouteTable& routeTable,
    bool              isLogin);

[[nodiscard]] SessionHandoffPlan PlanZoneServerChange(
    WorldSession&                                session,
    const RouteTable&                            routeTable,
    const bahamut::ipc::ZoneTransferDestination& destination,
    const bahamut::ipc::AirshipTransferContext&  airshipTransfer = {});

[[nodiscard]] SessionHandoffPlan ApplySessionEndConfirm(
    WorldSession&                          session,
    const RouteTable&                      routeTable,
    const bahamut::ipc::SessionEndConfirm& confirm);

} // namespace bahamut::world
