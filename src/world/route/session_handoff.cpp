#include "session_handoff.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>

namespace bahamut::world
{
namespace
{

// A forgotten rejection could start a stale handoff, so a full list refuses all
// further airship travel for this World owner instead of evicting.
constexpr std::size_t kRejectedAirshipTransferLimit = 8;

BackendSend MakeBackendSend(const WorldSession& session, const ZoneEndpoint& target, bahamut::ipc::AnyMessage message)
{
    std::visit([&](auto& value)
               {
                   if constexpr (requires { value.admissionStatus; })
                   {
                       value.admissionStatus = GrantFor(session, target);
                   }
               },
               message);
    const bool suppressReply = session.freshAirshipReload &&
                               (std::holds_alternative<bahamut::ipc::SessionEnd>(message) ||
                                (std::holds_alternative<bahamut::ipc::SessionBegin>(message) && std::get<bahamut::ipc::SessionBegin>(message).requestId.Valid()));
    return BackendSend{ target, std::move(message), CaptureSessionScope(session, target), suppressReply };
}

bool AllocateAttachment(WorldSession& session, const ZoneEndpoint& target)
{
    if (session.nextAttachmentGeneration == 0)
    {
        return false;
    }
    const auto peer                  = CapturePeerScope(session, target);
    session.attachmentScope          = { peer.kind == bahamut::ipc::MessageScope::Peer ? bahamut::ipc::MessageScope::Session : bahamut::ipc::MessageScope::Invalid,
                                         session.sessionId,
                                         session.registrationGeneration,
                                         session.nextAttachmentGeneration,
                                         peer.peerIncarnation };
    session.nextAttachmentGeneration = session.nextAttachmentGeneration == std::numeric_limits<std::uint64_t>::max()
                                           ? 0
                                           : session.nextAttachmentGeneration + 1;
    session.attachmentConfirmed      = false;
    return true;
}

} // namespace

bahamut::ipc::IpcScope CapturePeerScope(const WorldSession& session, const ZoneEndpoint& target)
{
    for (const auto& [endpoint, incarnation] : session.ipcAssociations)
    {
        if (endpoint == target && bahamut::ipc::IsNonzeroNonce(incarnation))
        {
            return { bahamut::ipc::MessageScope::Peer, 0, 0, 0, incarnation };
        }
    }
    return {};
}

bahamut::ipc::IpcScope CaptureSessionScope(const WorldSession& session, const ZoneEndpoint& target)
{
    if (session.currentRoute == target)
    {
        return session.attachmentScope;
    }
    if (session.zoneRequestSource == target)
    {
        return session.zoneRequestSourceScope;
    }
    return {};
}

bahamut::ipc::AdmissionStatus GrantFor(const WorldSession& session, const ZoneEndpoint& endpoint)
{
    const auto grant = std::find_if(session.mapGrants.begin(), session.mapGrants.end(), [&](const auto& value)
                                    {
                                        return value.endpoint == endpoint;
                                    });
    return grant == session.mapGrants.end() ? bahamut::ipc::AdmissionStatus{} : grant->admissionStatus;
}

std::vector<BackendSend> GrantReleasesFor(const WorldSession& session)
{
    std::vector<BackendSend> releases;
    for (const auto& grant : session.mapGrants)
    {
        if (grant.barrier.Valid() && grant.admissionStatus.incarnation.Valid())
        {
            releases.push_back({ grant.endpoint, bahamut::ipc::MapAdmissionRelease{ session.sessionId, grant.barrier, grant.admissionStatus.incarnation }, grant.scope });
        }
    }
    return releases;
}

bool SessionHandoffPlan::Succeeded() const
{
    return error == SessionHandoffError::None;
}

SessionHandoffPlan PlanInitialSessionBegin(
    WorldSession&     session,
    const RouteTable& routeTable,
    bool              isLogin)
{
    const ZoneServer* zoneServer = routeTable.GetZoneServer(session.currentZoneId);
    if (zoneServer == nullptr)
    {
        return { SessionHandoffAction::None, SessionHandoffError::MissingRoute, std::nullopt };
    }

    if (!AllocateAttachment(session, zoneServer->Endpoint()))
    {
        return { SessionHandoffAction::None, SessionHandoffError::IdentityExhausted, std::nullopt };
    }
    session.currentRoute = zoneServer->Endpoint();
    BackendSend send     = MakeBackendSend(
        session,
        zoneServer->Endpoint(),
        bahamut::ipc::SessionBegin{ session.sessionId, isLogin, 0, session.registrationGeneration });

    session.currentRoute            = zoneServer->Endpoint();
    session.pendingRoute            = std::nullopt;
    session.pendingEndDestination   = {};
    session.pendingAirshipTransfer  = {};
    session.arrivingAirshipTransfer = {};
    session.initialLoginPending     = isLogin;

    return { SessionHandoffAction::SendSessionBegin, SessionHandoffError::None, std::move(send) };
}

SessionHandoffPlan PlanZoneServerChange(
    WorldSession&                                session,
    const RouteTable&                            routeTable,
    const bahamut::ipc::ZoneTransferDestination& destination,
    const bahamut::ipc::AirshipTransferContext&  airshipTransfer)
{
    const bool hasAirshipTransfer = bahamut::ipc::HasAirshipTransferContext(airshipTransfer);
    if (session.pendingZoneRequest || session.arrivingZoneRequest)
    {
        return { SessionHandoffAction::None, SessionHandoffError::RequestBusy, std::nullopt };
    }
    if (bahamut::ipc::HasAirshipTransferContext(session.pendingAirshipTransfer) ||
        bahamut::ipc::HasAirshipTransferContext(session.arrivingAirshipTransfer) ||
        (hasAirshipTransfer &&
         (!bahamut::ipc::ValidAirshipTransferContext(airshipTransfer, session.sessionId) || session.pendingRoute.has_value())))
    {
        return { SessionHandoffAction::None, SessionHandoffError::AirshipRefused, std::nullopt };
    }

    const ZoneServer* destinationServer = routeTable.GetZoneServer(destination.destinationZoneId);
    if (hasAirshipTransfer &&
        (session.rejectedAirshipTransfers.size() >= kRejectedAirshipTransferLimit ||
         std::find(session.rejectedAirshipTransfers.begin(), session.rejectedAirshipTransfers.end(), airshipTransfer) != session.rejectedAirshipTransfers.end()))
    {
        return { SessionHandoffAction::None, SessionHandoffError::AirshipRejected, std::nullopt };
    }
    if (hasAirshipTransfer &&
        (destinationServer == nullptr || session.currentRoute == destinationServer->Endpoint()))
    {
        session.rejectedAirshipTransfers.push_back(airshipTransfer);
        return { SessionHandoffAction::None, SessionHandoffError::AirshipRejected, std::nullopt };
    }
    if (destinationServer == nullptr)
    {
        return { SessionHandoffAction::None, SessionHandoffError::MissingRoute, std::nullopt };
    }

    if (!session.currentRoute.has_value())
    {
        return { SessionHandoffAction::None, SessionHandoffError::MissingCurrentRoute, std::nullopt };
    }

    if (*session.currentRoute == destinationServer->Endpoint())
    {
        session.currentZoneId         = destination.destinationZoneId;
        session.pendingRoute          = std::nullopt;
        session.pendingEndDestination = {};
        return { SessionHandoffAction::None, SessionHandoffError::None, std::nullopt };
    }

    BackendSend send = MakeBackendSend(
        session,
        *session.currentRoute,
        bahamut::ipc::SessionEnd{ session.sessionId, destination, session.registrationGeneration, airshipTransfer });

    std::get<bahamut::ipc::SessionEnd>(send.message).destinationAdmissionStatus = GrantFor(session, destinationServer->Endpoint());

    session.currentZoneId          = destination.destinationZoneId;
    session.pendingRoute           = destinationServer->Endpoint();
    session.pendingEndDestination  = destination;
    session.pendingAirshipTransfer = airshipTransfer;
    return { SessionHandoffAction::SendSessionEnd, SessionHandoffError::None, std::move(send) };
}

SessionHandoffPlan ApplySessionEndConfirm(
    WorldSession&                          session,
    const RouteTable&                      routeTable,
    const bahamut::ipc::SessionEndConfirm& confirm)
{
    if (confirm.sessionId != session.sessionId)
    {
        return { SessionHandoffAction::None, SessionHandoffError::SessionMismatch, std::nullopt };
    }

    if (confirm.destinationZone == 0)
    {
        session.currentRoute            = std::nullopt;
        session.pendingRoute            = std::nullopt;
        session.pendingEndDestination   = {};
        session.pendingAirshipTransfer  = {};
        session.arrivingAirshipTransfer = {};
        return { SessionHandoffAction::LogoutComplete, SessionHandoffError::None, std::nullopt };
    }

    const ZoneServer* destinationServer = routeTable.GetZoneServer(confirm.destinationZone);
    if (destinationServer == nullptr)
    {
        return { SessionHandoffAction::None, SessionHandoffError::MissingRoute, std::nullopt };
    }

    if (!AllocateAttachment(session, destinationServer->Endpoint()))
    {
        return { SessionHandoffAction::None, SessionHandoffError::IdentityExhausted, std::nullopt };
    }
    for (auto& grant : session.mapGrants)
    {
        if (grant.endpoint == destinationServer->Endpoint())
        {
            grant.admissionStatus.mapRegistrationGeneration = 0;
        }
    }
    session.currentRoute = destinationServer->Endpoint();
    BackendSend send     = MakeBackendSend(
        session,
        destinationServer->Endpoint(),
        bahamut::ipc::SessionBegin{ session.sessionId, session.freshAirshipReload && session.initialLoginPending, session.activeLinkshellCrest, session.registrationGeneration, session.pendingAirshipTransfer, session.pendingZoneRequest ? session.pendingZoneRequest->requestId : bahamut::ipc::ZoneRequestId{}, {}, session.pendingZoneRequest ? session.pendingZoneRequest->admissionStatus : bahamut::ipc::AdmissionStatus{} });

    session.currentZoneId         = confirm.destinationZone;
    session.currentRoute          = destinationServer->Endpoint();
    session.pendingRoute          = std::nullopt;
    session.pendingEndDestination = {};
    session.currentZoneRequestId  = session.pendingZoneRequest ? session.pendingZoneRequest->requestId : bahamut::ipc::ZoneRequestId{};
    session.arrivingZoneRequest   = session.pendingZoneRequest;
    session.pendingZoneRequest.reset();
    session.arrivingAirshipTransfer = session.pendingAirshipTransfer;
    session.pendingAirshipTransfer  = {};

    return { SessionHandoffAction::SendSessionBegin, SessionHandoffError::None, std::move(send) };
}

} // namespace bahamut::world
