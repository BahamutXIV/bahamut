#include "client_session.h"

#include "log/log.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "route/character_zone.h"

#include <algorithm>
#include <utility>

namespace bahamut::world
{
namespace
{

bahamut::ipc::WorldError MakeZoneRequestResult(
    const WorldSession&                         session,
    const bahamut::ipc::WorldRequestZoneChange& request,
    std::uint32_t                               code,
    const ZoneEndpoint&                         target)
{
    bahamut::ipc::WorldError result{ request.sessionId, code, request.sessionGeneration, request.airshipTransfer, request.requestId };
    result.admissionStatus       = GrantFor(session, target);
    result.sourceAdmissionStatus = request.admissionStatus;
    if (const auto destination = session.pendingRoute ? session.pendingRoute : session.currentRoute)
    {
        result.destinationAdmissionStatus = GrantFor(session, *destination);
    }
    return result;
}

WorldBackendSessionError ToBackendSessionError(SessionHandoffError error)
{
    switch (error)
    {
        case SessionHandoffError::MissingRoute:
        case SessionHandoffError::MissingCurrentRoute:
            return WorldBackendSessionError::MissingRoute;
        case SessionHandoffError::SessionMismatch:
            return WorldBackendSessionError::SessionMismatch;
        // An airship refusal is reported to the map by WorldError; the plan error only logs.
        case SessionHandoffError::AirshipRefused:
        case SessionHandoffError::AirshipRejected:
        case SessionHandoffError::RequestBusy:
        case SessionHandoffError::IdentityExhausted:
            return WorldBackendSessionError::InvalidPacket;
        case SessionHandoffError::None:
            return WorldBackendSessionError::None;
    }

    return WorldBackendSessionError::InvalidPacket;
}

} // namespace

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyScopedSessionBeginConfirm(
    const bahamut::ipc::IpcScope& scope, const bahamut::ipc::SessionBeginConfirm& message)
{
    if (scope.sessionId != message.sessionId || !MatchesIpcScope(scope))
    {
        return { WorldBackendSessionAction::None, WorldBackendSessionError::SessionMismatch, message.sessionId };
    }
    auto& session = zoneSessions_.at(message.sessionId);
    if (message.requestId != session.currentZoneRequestId ||
        message.airshipTransfer != session.arrivingAirshipTransfer)
    {
        return { WorldBackendSessionAction::None, WorldBackendSessionError::SessionMismatch, message.sessionId };
    }
    if (message.errorCode != 0 && !bahamut::ipc::HasAirshipTransferContext(session.arrivingAirshipTransfer))
    {
        if (session.attachmentConfirmed || message.reloadOnly)
        {
            return { WorldBackendSessionAction::None, WorldBackendSessionError::SessionMismatch, message.sessionId };
        }
        auto plan = ApplyClientDisconnect(message.sessionId);
        if (const auto owner = retiringMapOwners_.find(message.sessionId); owner != retiringMapOwners_.end())
        {
            owner->second.periodicRetry = true;
        }
        return plan;
    }
    auto plan = ApplyBackendSessionBeginConfirm(message);
    if (plan.Succeeded() && (plan.action == WorldBackendSessionAction::SessionBeginConfirmed || message.reloadOnly))
    {
        zoneSessions_.at(message.sessionId).attachmentConfirmed = true;
    }
    return plan;
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendSessionBeginConfirm(
    const bahamut::ipc::SessionBeginConfirm& message)
{
    std::uint32_t sessionId = message.sessionId;
    auto          found     = zoneSessions_.find(sessionId);
    if (found == zoneSessions_.end())
    {
        return { WorldBackendSessionAction::None, WorldBackendSessionError::MissingSession, sessionId, std::nullopt };
    }

    WorldSession& session = found->second;
    if (message.reloadOnly)
    {
        if (!admissionBarrierPredicate_ || message.errorCode != 0 || !session.initialLoginPending ||
            message.requestId.Valid() || bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer) ||
            session.currentZoneRequestId.Valid() || session.pendingZoneRequest || session.arrivingZoneRequest || !session.currentRoute ||
            !message.admissionStatus.Valid() || !message.admissionStatus.mapRegistrationGeneration ||
            message.admissionStatus.worldRegistrationGeneration != session.registrationGeneration)
        {
            return { WorldBackendSessionAction::None, WorldBackendSessionError::SessionMismatch, sessionId };
        }
        for (auto& grant : session.mapGrants)
        {
            if (grant.endpoint == *session.currentRoute && grant.admissionStatus.incarnation == message.admissionStatus.incarnation &&
                grant.admissionStatus.grant == message.admissionStatus.grant && grant.admissionStatus.worldRegistrationGeneration == message.admissionStatus.worldRegistrationGeneration &&
                (!grant.admissionStatus.mapRegistrationGeneration || grant.admissionStatus == message.admissionStatus))
            {
                grant.admissionStatus      = message.admissionStatus;
                session.freshAirshipReload = true;
                return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId };
            }
        }
        return { WorldBackendSessionAction::None, WorldBackendSessionError::SessionMismatch, sessionId };
    }
    if (!session.arrivingZoneRequest && message.requestId.Valid() && message.errorCode == 0 && session.currentRoute)
    {
        for (const auto& terminal : session.terminalZoneRequests)
        {
            if (terminal.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded && terminal.request.requestId == message.requestId &&
                terminal.request.airshipTransfer == message.airshipTransfer)
            {
                WorldBackendSessionPlan replay;
                replay.sessionId = sessionId;
                replay.backendSends.push_back({ terminal.source, MakeZoneRequestResult(session, terminal.request, 0, terminal.source), terminal.scope });
                if (*session.currentRoute != terminal.source)
                {
                    replay.backendSends.push_back({ *session.currentRoute, MakeZoneRequestResult(session, terminal.request, 0, *session.currentRoute), session.attachmentScope });
                }
                return replay;
            }
        }
    }
    if (message.errorCode != 0 && session.arrivingZoneRequest && session.arrivingZoneRequest->requestId == message.requestId &&
        session.arrivingZoneRequest->airshipTransfer == message.airshipTransfer &&
        !bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer) &&
        !bahamut::ipc::HasAirshipTransferContext(session.arrivingAirshipTransfer))
    {
        // The source writer already saved and left, and no Begin retry driver exists, so
        // a failed generic admission ends the session. Its retiring owner is marked for
        // periodic End retry, which releases the destination writer and answers the source.
        ShowWarningFmt(
            "ipc: destination admission failed for zone request: sessionId={} errorCode={}; ending session",
            sessionId,
            message.errorCode);
        WorldBackendSessionPlan plan = ApplyClientDisconnect(sessionId);
        if (const auto owner = retiringMapOwners_.find(sessionId); owner != retiringMapOwners_.end())
        {
            owner->second.periodicRetry = true;
        }
        return plan;
    }
    if (session.arrivingZoneRequest || message.requestId.Valid())
    {
        if (!session.arrivingZoneRequest || session.arrivingZoneRequest->requestId != message.requestId || message.errorCode != 0 ||
            session.arrivingZoneRequest->airshipTransfer != message.airshipTransfer)
        {
            return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
        }
    }
    // Only the exact successful confirmation completes an airship arrival; any
    // other confirmation is dropped and the arriving context is retained.
    if (bahamut::ipc::HasAirshipTransferContext(session.arrivingAirshipTransfer) ||
        bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer))
    {
        if (message.errorCode != 0 || message.airshipTransfer != session.arrivingAirshipTransfer)
        {
            return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
        }
        session.arrivingAirshipTransfer = {};
    }

    // A session admitted through the barrier binds the Map registration this
    // confirm names to its grant. Other sessions hold no grant.
    if (session.currentRoute && message.errorCode == 0 && GrantFor(session, *session.currentRoute).Valid())
    {
        if (!message.admissionStatus.Valid() || !message.admissionStatus.mapRegistrationGeneration ||
            (!session.arrivingZoneRequest && session.currentZoneRequestId != message.requestId))
        {
            return { WorldBackendSessionAction::None, WorldBackendSessionError::SessionMismatch, sessionId };
        }
        for (auto& grant : session.mapGrants)
        {
            if (grant.endpoint == *session.currentRoute)
            {
                if (grant.admissionStatus.incarnation != message.admissionStatus.incarnation || grant.admissionStatus.grant != message.admissionStatus.grant ||
                    grant.admissionStatus.worldRegistrationGeneration != message.admissionStatus.worldRegistrationGeneration)
                {
                    return { WorldBackendSessionAction::None, WorldBackendSessionError::SessionMismatch, sessionId };
                }
                grant.admissionStatus = message.admissionStatus;
            }
        }
    }

    WorldBackendSessionPlan plan{ WorldBackendSessionAction::SessionBeginConfirmed, WorldBackendSessionError::None, sessionId, std::nullopt };
    if (session.arrivingZoneRequest && session.zoneRequestSource)
    {
        const auto request = *session.arrivingZoneRequest;
        const auto source  = *session.zoneRequestSource;
        plan.backendSends.push_back({ source, MakeZoneRequestResult(session, request, bahamut::ipc::kWorldZoneChangeSucceeded, source), session.zoneRequestSourceScope });
        if (session.currentRoute && *session.currentRoute != source)
        {
            plan.backendSends.push_back({ *session.currentRoute, MakeZoneRequestResult(session, request, bahamut::ipc::kWorldZoneChangeSucceeded, *session.currentRoute), session.attachmentScope });
        }
        session.terminalZoneRequests.push_back({ request, source, 0, session.zoneRequestSourceScope });
        session.arrivingZoneRequest.reset();
        session.zoneRequestSource.reset();
    }
    // The admitting map has no roster for a session that just arrived, so it
    // receives the authoritative party state once admission is confirmed.
    if (const std::optional<WorldPartySnapshot> party = partyManager_.GetPartySnapshot(sessionId);
        party.has_value() && party.value().memberActorIds.size() > 1)
    {
        WorldPartyResult refresh;
        refresh.actorId = sessionId;
        refresh.dirtyParties.push_back(*party);
        WorldBackendSessionPlan partyPlan = BuildPartyBackendPlan(sessionId, refresh);
        if (partyPlan.Succeeded())
        {
            plan.backendSends.insert(plan.backendSends.end(), std::make_move_iterator(partyPlan.backendSends.begin()), std::make_move_iterator(partyPlan.backendSends.end()));
        }
    }
    if (message.errorCode == 0)
    {
        session.initialLoginPending = false;
        session.freshAirshipReload  = false;
        if (session.pendingLoginControl)
        {
            const auto replay = BuildLoginReplayPlan(sessionId, *session.pendingLoginControl);
            if (!replay.Succeeded())
            {
                plan.error = WorldBackendSessionError::RepositoryFailure;
                return plan;
            }
            session.pendingLoginControl.reset();
            plan.clientPacketSends.insert(plan.clientPacketSends.end(), replay.clientPacketSends.begin(), replay.clientPacketSends.end());
            plan.backendSends.insert(plan.backendSends.end(), replay.backendSends.begin(), replay.backendSends.end());
        }
    }
    return plan;
}

bool WorldClientSessionRegistry::ConfirmsRetiringMapOwner(
    const RetiringMapOwner&                owner,
    const bahamut::ipc::SessionEndConfirm& message)
{
    const WorldSession& session         = owner.session;
    const auto&         airshipTransfer = session.pendingRoute.has_value()
                                              ? session.pendingAirshipTransfer
                                              : session.arrivingAirshipTransfer;
    return message.errorCode == 0 &&
           message.worldRegistrationGeneration == session.registrationGeneration &&
           message.destinationZone == owner.destination.destinationZoneId &&
           message.airshipTransfer == airshipTransfer &&
           message.requestId == (session.pendingZoneRequest ? session.pendingZoneRequest->requestId : session.arrivingZoneRequest ? session.arrivingZoneRequest->requestId
                                                                                                                                  : session.currentZoneRequestId);
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendSessionEndConfirm(
    const bahamut::ipc::SessionEndConfirm& message,
    const RouteTable&                      routeTable)
{
    std::uint32_t sessionId = message.sessionId;
    // A superseded owner's exact confirmation ends its retries and nothing else.
    if (const auto superseded = std::find_if(supersededMapOwners_.begin(), supersededMapOwners_.end(), [&](const RetiringMapOwner& owner)
                                             {
                                                 return owner.session.sessionId == sessionId && ConfirmsRetiringMapOwner(owner, message);
                                             });
        superseded != supersededMapOwners_.end())
    {
        supersededMapOwners_.erase(superseded);
        return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
    }
    if (const auto retiring = retiringMapOwners_.find(sessionId); retiring != retiringMapOwners_.end())
    {
        const WorldSession& session = retiring->second.session;
        if (ConfirmsRetiringMapOwner(retiring->second, message))
        {
            WorldBackendSessionPlan plan{ WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
            const auto&             request = session.pendingZoneRequest ? session.pendingZoneRequest : session.arrivingZoneRequest;
            if (request && session.zoneRequestSource)
            {
                plan.backendSends.push_back({ *session.zoneRequestSource, MakeZoneRequestResult(session, *request, 0, *session.zoneRequestSource), session.zoneRequestSourceScope });
            }
            if (admissionConfig_.claimCharacterSessions)
            {
                ReleaseCharacterSession(sessionId, session.sessionKey);
            }
            retiringMapOwners_.erase(retiring);
            return plan;
        }
        return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
    }
    auto found = zoneSessions_.find(sessionId);
    if (found == zoneSessions_.end())
    {
        return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
    }

    const WorldSession& session     = found->second;
    const ZoneServer*   destination = routeTable.GetZoneServer(message.destinationZone);
    if (message.errorCode != 0 || message.worldRegistrationGeneration != session.registrationGeneration ||
        message.destinationZone == 0 || !session.pendingRoute.has_value() ||
        message.destinationZone != session.currentZoneId || destination == nullptr ||
        destination->Endpoint() != *session.pendingRoute || message.airshipTransfer != session.pendingAirshipTransfer ||
        message.requestId != (session.pendingZoneRequest ? session.pendingZoneRequest->requestId : bahamut::ipc::ZoneRequestId{}))
    {
        return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
    }

    SessionHandoffPlan handoff = ApplySessionEndConfirm(found->second, routeTable, message);
    if (!handoff.Succeeded())
    {
        if (handoff.error == SessionHandoffError::IdentityExhausted)
        {
            auto plan = ApplyClientDisconnect(sessionId);
            if (const auto owner = retiringMapOwners_.find(sessionId); owner != retiringMapOwners_.end())
            {
                owner->second.periodicRetry = true;
            }
            return plan;
        }
        return { WorldBackendSessionAction::None, ToBackendSessionError(handoff.error), sessionId, std::nullopt };
    }

    if (handoff.action == SessionHandoffAction::LogoutComplete)
    {
        if (admissionConfig_.claimCharacterSessions)
        {
            ReleaseCharacterSession(sessionId, found->second.sessionKey);
        }
        WorldBackendSessionPlan plan;
        plan.action       = WorldBackendSessionAction::LogoutComplete;
        plan.sessionId    = sessionId;
        plan.backendSends = GrantReleasesFor(found->second);
        EraseDepartingSession(plan, sessionId);
        return plan;
    }

    if (handoff.action == SessionHandoffAction::SendSessionBegin)
    {
        WorldBackendSessionPlan plan{ WorldBackendSessionAction::SendSessionBegin, WorldBackendSessionError::None, sessionId, std::move(handoff.send) };
        // The old attachment's deferred responses are no longer authorized.
        for (const std::uint64_t groupId : found->second.pendingTradeRosterDeletes)
        {
            if (auto packet = protocol::map::BuildDeleteGroupPacket(sessionId, groupId))
            {
                plan.clientPacketSends.push_back(MakeClientPacketSend(sessionId, std::move(*packet)));
            }
        }
        ReleaseDepartingTradeRelation(plan, sessionId);
        return plan;
    }

    return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyBackendWorldRequestZoneChange(
    const bahamut::ipc::WorldRequestZoneChange& message,
    const RouteTable&                           routeTable)
{
    std::uint32_t sessionId = message.sessionId;
    if (const auto retiring = retiringMapOwners_.find(sessionId); retiring != retiringMapOwners_.end())
    {
        auto&                   owner = retiring->second.session;
        WorldBackendSessionPlan plan;
        plan.sessionId = sessionId;
        if (!message.requestId.Valid() || message.worldRegistrationGeneration != owner.registrationGeneration || !owner.currentRoute)
        {
            return plan;
        }
        const auto& active = owner.pendingZoneRequest ? owner.pendingZoneRequest : owner.arrivingZoneRequest;
        if (active && active->requestId == message.requestId)
        {
            // Accepted work remains unknown until the retained writer's exact End proof.
            return plan;
        }
        for (const auto& terminal : owner.terminalZoneRequests)
        {
            if (terminal.request.requestId == message.requestId)
            {
                if (bahamut::ipc::ToBytes(terminal.request) == bahamut::ipc::ToBytes(message))
                {
                    plan.error = terminal.errorCode == 0 ? WorldBackendSessionError::None : WorldBackendSessionError::InvalidPacket;
                    plan.backendSends.push_back({ terminal.source, MakeZoneRequestResult(owner, message, terminal.errorCode, terminal.source), terminal.scope });
                }
                return plan;
            }
        }
        const auto errorCode = bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer)
                                   ? bahamut::ipc::kWorldErrorZoneChangeAirshipRefused
                                   : bahamut::ipc::kWorldErrorZoneChangeBusy;
        plan.error           = WorldBackendSessionError::InvalidPacket;
        plan.backendSends.push_back({ *owner.currentRoute, MakeZoneRequestResult(owner, message, errorCode, *owner.currentRoute), owner.attachmentScope });
        owner.terminalZoneRequests.push_back({ message, *owner.currentRoute, errorCode, owner.attachmentScope });
        return plan;
    }
    auto found = zoneSessions_.find(sessionId);
    if (found == zoneSessions_.end())
    {
        return { WorldBackendSessionAction::None, WorldBackendSessionError::MissingSession, sessionId, std::nullopt };
    }

    auto& session = found->second;
    if (!message.requestId.Valid() || message.worldRegistrationGeneration != session.registrationGeneration)
    {
        return { WorldBackendSessionAction::None, WorldBackendSessionError::InvalidPacket, sessionId, std::nullopt };
    }
    for (const auto& terminal : session.terminalZoneRequests)
    {
        if (terminal.request.requestId == message.requestId)
        {
            WorldBackendSessionPlan plan;
            plan.sessionId = sessionId;
            if (bahamut::ipc::ToBytes(terminal.request) == bahamut::ipc::ToBytes(message))
            {
                plan.backendSends.push_back({ terminal.source, MakeZoneRequestResult(session, message, terminal.errorCode, terminal.source), terminal.scope });
            }
            return plan;
        }
    }
    if (session.pendingZoneRequest || session.arrivingZoneRequest)
    {
        const auto&             active = session.pendingZoneRequest ? *session.pendingZoneRequest : *session.arrivingZoneRequest;
        WorldBackendSessionPlan plan;
        plan.sessionId = sessionId;
        if (active.requestId == message.requestId)
        {
            if (session.pendingZoneRequest && session.currentRoute &&
                bahamut::ipc::ToBytes(active) == bahamut::ipc::ToBytes(message))
            {
                plan.backendSends.push_back({ *session.currentRoute, bahamut::ipc::SessionEnd{ sessionId, active.destination, session.registrationGeneration, active.airshipTransfer, active.requestId, GrantFor(session, *session.currentRoute), session.pendingRoute ? GrantFor(session, *session.pendingRoute) : bahamut::ipc::AdmissionStatus{} }, session.attachmentScope, session.freshAirshipReload });
            }
            else if (session.arrivingZoneRequest && session.currentRoute &&
                     bahamut::ipc::ToBytes(active) == bahamut::ipc::ToBytes(message))
            {
                plan.backendSends.push_back({ *session.currentRoute, bahamut::ipc::SessionBegin{ sessionId, session.freshAirshipReload && session.initialLoginPending, session.activeLinkshellCrest, session.registrationGeneration, active.airshipTransfer, active.requestId, GrantFor(session, *session.currentRoute), active.admissionStatus }, session.attachmentScope, session.freshAirshipReload });
            }
            return plan;
        }
        if (session.currentRoute)
        {
            const auto errorCode = bahamut::ipc::HasAirshipTransferContext(active.airshipTransfer) ||
                                           bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer)
                                       ? bahamut::ipc::kWorldErrorZoneChangeAirshipRefused
                                       : bahamut::ipc::kWorldErrorZoneChangeBusy;
            plan.backendSends.push_back({ *session.currentRoute, MakeZoneRequestResult(session, message, errorCode, *session.currentRoute), session.attachmentScope });
            session.terminalZoneRequests.push_back({ message, *session.currentRoute, errorCode, session.attachmentScope });
        }
        return plan;
    }
    const auto         source  = session.currentRoute;
    SessionHandoffPlan handoff = PlanZoneServerChange(found->second, routeTable, message.destination, message.airshipTransfer);
    if (!handoff.Succeeded())
    {
        WorldBackendSessionPlan plan{ WorldBackendSessionAction::None, ToBackendSessionError(handoff.error), sessionId, std::nullopt };
        // Echo source registration and prepared identity for domain-specific reload.
        if (session.currentRoute.has_value())
        {
            const std::uint32_t errorCode = handoff.error == SessionHandoffError::AirshipRejected
                                                ? bahamut::ipc::kWorldErrorZoneChangeAirshipRejected
                                            : handoff.error == SessionHandoffError::AirshipRefused
                                                ? bahamut::ipc::kWorldErrorZoneChangeAirshipRefused
                                            : message.destination.destinationZoneId == 0
                                                ? bahamut::ipc::kWorldErrorZoneChangeInvalidDestination
                                                : bahamut::ipc::kWorldErrorZoneChangeMissingRoute;
            plan.backendSends.push_back(
                { *session.currentRoute, MakeZoneRequestResult(session, message, errorCode, *session.currentRoute), session.attachmentScope });
        }
        if (source)
        {
            const auto& result = std::get<bahamut::ipc::WorldError>(plan.backendSends.back().message);
            session.terminalZoneRequests.push_back({ message, *source, result.errorCode, session.attachmentScope });
        }
        return plan;
    }

    if (handoff.action == SessionHandoffAction::SendSessionEnd)
    {
        session.pendingZoneRequest                                          = message;
        session.zoneRequestSource                                           = source;
        session.zoneRequestSourceScope                                      = session.attachmentScope;
        std::get<bahamut::ipc::SessionEnd>(handoff.send->message).requestId = message.requestId;
        return { WorldBackendSessionAction::SendSessionEnd, WorldBackendSessionError::None, sessionId, std::move(handoff.send) };
    }

    WorldBackendSessionPlan plan{ WorldBackendSessionAction::SameEndpointZoneChange, WorldBackendSessionError::None, sessionId, std::nullopt };
    if (source)
    {
        plan.backendSends.push_back({ *source, MakeZoneRequestResult(session, message, 0, *source), session.attachmentScope });
        session.terminalZoneRequests.push_back({ message, *source, 0, session.attachmentScope });
    }
    return plan;
}

} // namespace bahamut::world
