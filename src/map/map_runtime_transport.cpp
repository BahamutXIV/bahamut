#include "data/enums/status_effect.h"
#include "map_runtime.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "map_runtime_social.h"

#include "actor/achievement_data.h"
#include "actor/character_persistence.h"
#include "actor/character_session_owner.h"
#include "actor/character_state.h"
#include "actor/player_init.h"
#include "actor/static_actors.h"
#include "actor/status_effect.h"
#include "actor/status_effect_container.h"
#include "battle/combo_presentation.h"
#include "client_packet_targets.h"
#include "command/command_acquisition.h"
#include "fishing/fishing_data.h"
#include "guildleve_journal.h"
#include "log/log.h"
#include "map_settings.h"
#include "mob/loot.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x013c_command_result_x00.h"
#include "protocol/game/s2c/0x0193_set_control_state.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "session_lifecycle.h"
#include "zone/zone_in.h"
#include "zone/zone_in_dispatch.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <random>
#include <span>
#include <variant>
#include <vector>

namespace bahamut::map
{
namespace
{

constexpr double kAreaOfInterestRadiusYalms = 50.0;

// LogoutCommand: xivl-client-data:manifests/staticactor_class_paths.json
constexpr std::uint32_t kLogoutCommandOwner = kStaticActorIdBase | 24219U;

bool canBroadcastToRetainedPeer(const protocol::SubPacket& packet)
{
    const auto opcode = packet.GameOpcode();
    if (!opcode)
    {
        return false;
    }
    // Retained peers know the source, but may know none of its new zone's actors.
    // Only source-only updates and self-targeted command results can cross zones.
    using protocol::MapServerOpcode;
    using namespace protocol::map;
    std::size_t capacity    = 0;
    std::size_t payloadSize = 0;
    switch (static_cast<MapServerOpcode>(*opcode))
    {
        case MapServerOpcode::SetActorState:
        case MapServerOpcode::SetActorSubStat:
        case MapServerOpcode::SetActorIcon:
        case MapServerOpcode::SetActorSpeed:
        case MapServerOpcode::MoveActorToPosition:
        case MapServerOpcode::SetActorAppearance:
        case MapServerOpcode::SetSheathedWeaponHidden:
        case MapServerOpcode::SetDisplayName:
            return true;
        case MapServerOpcode::SetActorPosition:
        case MapServerOpcode::Unknown0xE1:
        {
            if (packet.payload.size() < 2U * sizeof(std::uint32_t))
            {
                return false;
            }
            protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(sizeof(std::uint32_t)));
            return reader.ReadUInt32() == packet.header.sourceId;
        }
        case MapServerOpcode::CommandResultX01:
            capacity    = 1;
            payloadSize = kCommandResultX01PayloadSize;
            break;
        case MapServerOpcode::CommandResultX10:
            capacity    = kCommandResultX10Capacity;
            payloadSize = kCommandResultX10PayloadSize;
            break;
        case MapServerOpcode::CommandResultX18:
            capacity    = kCommandResultX18Capacity;
            payloadSize = kCommandResultX18PayloadSize;
            break;
        case MapServerOpcode::CommandResultX00:
            payloadSize = kCommandResultX00PayloadSize;
            break;
        default:
            return false;
    }
    if (packet.payload.size() < payloadSize)
    {
        return false;
    }
    const std::span<const std::uint8_t> payload(packet.payload);
    protocol::ByteReader                sourceReader(payload);
    protocol::ByteReader                countReader(payload.subspan(kCommandResultCountOffset));
    const auto                          count = countReader.ReadUInt32();
    if (sourceReader.ReadUInt32() != packet.header.sourceId || !count || (*count == 0 && capacity != 0) || *count > capacity)
    {
        return false;
    }
    protocol::ByteReader targets(payload.subspan(kCommandResultX01TargetIdOffset));
    for (std::uint32_t index = 0; index < *count; ++index)
    {
        if (targets.ReadUInt32() != packet.header.sourceId)
        {
            return false;
        }
    }
    return true;
}

} // namespace

bool MapRuntimeMovement::AirshipPositionFenced(std::uint32_t characterId) const
{
    return airshipPositionFences_.contains(characterId);
}

bool MapRuntimeMovement::AirshipTravelHeld(const MapSession& session) const
{
    return session.airshipTravel || session.airshipPendingHeld ||
           (session.airshipBooking && session.airshipBooking->state == AirshipFinancialState::TransferPending) ||
           (session.character && AirshipPositionFenced(session.character->id));
}

void MapRuntimeMovement::InstallAirshipPositionFence(
    std::uint32_t                               characterId,
    std::uint64_t                               registrationGeneration,
    const bahamut::ipc::AirshipTransferContext& owner)
{
    airshipPositionFences_[characterId] = { registrationGeneration, owner };
}

void MapRuntimeMovement::ReleaseAirshipPositionFence(std::uint32_t characterId, std::uint64_t registrationGeneration)
{
    const auto found = airshipPositionFences_.find(characterId);
    if (found != airshipPositionFences_.end() && found->second.registrationGeneration == registrationGeneration)
    {
        airshipPositionFences_.erase(found);
    }
}

void MapRuntime::StampClientPacketTargets(
    std::vector<protocol::SubPacket>& packets,
    std::uint32_t                     sessionId)
{
    StampPacketTargets(packets, sessionId);
}

MapRuntime::QueuedZoneRequestScope::QueuedZoneRequestScope(MapRuntime& runtime, MapRuntimeResult& result)
: runtime_(runtime)
, sends_(result.backendSends)
, previous_(runtime.queuedZoneRequestScope_)
{
    runtime_.queuedZoneRequestScope_ = this;
}

MapRuntime::QueuedZoneRequestScope::~QueuedZoneRequestScope()
{
    runtime_.queuedZoneRequestScope_ = previous_;
}

bahamut::ipc::WorldRequestZoneChange MapRuntimeMovement::CreateZoneChangeRequest(
    std::uint32_t sessionId, const bahamut::ipc::ZoneTransferDestination& destination, const bahamut::ipc::AirshipTransferContext& airshipTransfer)
{
    auto* session = runtime_.sessions_.GetSession(sessionId);
    if (!session || !session->character || !runtime_.AuthorizeAdmissionTraffic(sessionId, session->admissionStatus))
    {
        return {};
    }
    for (const auto& owner : zoneRequestOwners_)
    {
        if (owner.request.sessionId != sessionId)
        {
            continue;
        }
        if (owner.request.sessionGeneration == session->registrationGeneration &&
            owner.request.worldRegistrationGeneration == session->worldRegistrationGeneration &&
            owner.request.airshipTransfer == airshipTransfer &&
            bahamut::ipc::ToBytes(owner.request.destination) == bahamut::ipc::ToBytes(destination))
        {
            return owner.request;
        }
        return {};
    }
    std::random_device          random;
    bahamut::ipc::ZoneRequestId id;
    do
    {
        id = { (static_cast<std::uint64_t>(random()) << 32) | random(), (static_cast<std::uint64_t>(random()) << 32) | random() };
    } while (!id.Valid());
    const MapPendingZoneTransferOrigin origin{ session->character->position, session->character->destinationZoneId, session->character->destinationSpawnType };
    session->pendingZoneTransferOrigin = origin;
    session->pendingZoneRequestId      = id;
    session->pendingZoneRequestResult.reset();
    bahamut::ipc::WorldRequestZoneChange request{ sessionId, destination, session->registrationGeneration, airshipTransfer, id, session->worldRegistrationGeneration };
    request.admissionStatus = session->admissionStatus;
    zoneRequestOwners_.push_back({ request, origin, false, OwnsFreshAirshipReload(*session), session->ipcScope });
    return request;
}

void MapRuntimeMovement::DiscardQueuedZoneChangeRequest(const bahamut::ipc::WorldRequestZoneChange& request)
{
    const auto erased = std::erase_if(zoneRequestOwners_, [&](const auto& owner)
                                      {
                                          return !owner.sent && owner.request.requestId == request.requestId &&
                                                 bahamut::ipc::ToBytes(owner.request) == bahamut::ipc::ToBytes(request);
                                      });
    if (auto* session = runtime_.sessions_.GetSession(request.sessionId);
        erased != 0 && session && session->registrationGeneration == request.sessionGeneration && session->pendingZoneRequestId == request.requestId)
    {
        session->pendingZoneRequestId = {};
        session->pendingZoneTransferOrigin.reset();
    }
}

bool MapRuntimeMovement::PublishZoneChangeRequest(const bahamut::ipc::WorldRequestZoneChange& request)
{
    auto* session = runtime_.sessions_.GetSession(request.sessionId);
    if (!runtime_.AuthorizeAdmissionTraffic(request.sessionId, request.admissionStatus) || !request.requestId.Valid() || !session || session->registrationGeneration != request.sessionGeneration ||
        session->worldRegistrationGeneration != request.worldRegistrationGeneration)
    {
        DiscardQueuedZoneChangeRequest(request);
        return false;
    }
    for (auto& owner : zoneRequestOwners_)
    {
        if (owner.request.requestId == request.requestId &&
            bahamut::ipc::ToBytes(owner.request) == bahamut::ipc::ToBytes(request) && owner.scope == session->ipcScope)
        {
            owner.sent = true;
            if (session->freshAirshipReloadStatus && session->airshipTravel &&
                OwnsFreshAirshipReload(*session) && session->airshipTravel->phase == MapAirshipTravelPhase::Requested &&
                session->airshipTravel->context == request.airshipTransfer)
            {
                session->airshipTravel->requestSent = true;
            }
            return true;
        }
    }
    return false;
}

bool MapRuntimeMovement::HasPendingFreshAirshipPublication(std::uint32_t id) const
{
    const auto* session = runtime_.sessions_.GetSession(id);
    if (!session || !session->freshAirshipReloadStatus)
    {
        return false;
    }
    if (session->airshipPendingHeld || session->incomingZoneAdmissionReloadPending)
    {
        return true;
    }
    const auto pending = runtime_.pendingSessionScopedBackendSends_.find(id);
    return pending != runtime_.pendingSessionScopedBackendSends_.end() && std::any_of(pending->second.begin(), pending->second.end(), [](const auto& envelope)
                                                                                      {
                                                                                          return std::holds_alternative<bahamut::ipc::SessionBeginConfirm>(envelope.message);
                                                                                      });
}

bool MapRuntimeMovement::IsFreshAirshipSessionEnd(const bahamut::ipc::SessionEnd& message) const
{
    if (const auto* session = runtime_.sessions_.GetSession(message.sessionId);
        session && session->freshAirshipReloadStatus && session->worldRegistrationGeneration == message.worldRegistrationGeneration)
    {
        return true;
    }
    return std::any_of(zoneRequestOwners_.begin(), zoneRequestOwners_.end(), [&](const auto& owner)
                       {
                           return owner.freshInitialLogin && owner.sent && owner.request.sessionId == message.sessionId &&
                                  owner.request.worldRegistrationGeneration == message.worldRegistrationGeneration &&
                                  owner.request.requestId == message.requestId && owner.request.airshipTransfer == message.airshipTransfer;
                       });
}

bool MapRuntimeMovement::OwnsSessionBeginConfirm(const bahamut::ipc::SessionBeginConfirm& confirm) const
{
    const auto* session = runtime_.sessions_.GetSession(confirm.sessionId);
    if (confirm.reloadOnly && (!session || !OwnsFreshAirshipReload(*session) || !session->airshipPendingHeld ||
                               !session->airshipTravel || session->airshipTravel->phase != MapAirshipTravelPhase::Requested || session->airshipTravel->transaction))
    {
        return false;
    }
    return runtime_.AuthorizeAdmissionTraffic(confirm.sessionId, confirm.admissionStatus) && session && (!runtime_.admissionBarrierEnabled_ || session->admissionStatus == confirm.admissionStatus) && session->incomingZoneRequestId == confirm.requestId &&
           session->incomingZoneRequestContext == confirm.airshipTransfer && session->incomingZoneAdmissionSucceeded &&
           (!session->airshipPendingHeld || confirm.reloadOnly) &&
           (!confirm.requestId.Valid() || session->incomingZoneRequestUnknown);
}

void MapRuntimeMovement::DropQueuedZoneRequests(std::uint32_t sessionId, std::uint64_t registrationGeneration)
{
    std::erase_if(zoneRequestOwners_, [sessionId, registrationGeneration](const auto& owner)
                  {
                      return !owner.sent && owner.request.sessionId == sessionId && owner.request.sessionGeneration == registrationGeneration;
                  });
    const auto dropSends = [sessionId, registrationGeneration](auto& sends)
    {
        std::erase_if(sends, [sessionId, registrationGeneration](const auto& message)
                      {
                          const auto& body = [&]() -> const bahamut::ipc::AnyMessage&
                          {
                              if constexpr (requires { message.message; })
                              {
                                  return message.message;
                              }
                              else
                              {
                                  return message;
                              }
                          }();
                          const auto* request = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&body);
                          return request && request->sessionId == sessionId && request->sessionGeneration == registrationGeneration;
                      });
    };
    for (auto& bucket : runtime_.pendingSessionScopedBackendSends_)
    {
        dropSends(bucket.second);
    }
    for (const auto* scope = runtime_.queuedZoneRequestScope_; scope; scope = scope->previous_)
    {
        dropSends(scope->sends_);
    }
}

bool MapRuntimeMovement::HasQueuedZoneRequest(std::uint32_t sessionId, std::uint64_t registrationGeneration, const bahamut::ipc::ZoneRequestId& ignoredIncoming, const bahamut::ipc::WorldRequestZoneChange* ignoredSent) const
{
    const auto ignored = [&](const auto& request)
    {
        return ignoredSent && bahamut::ipc::ToBytes(request) == bahamut::ipc::ToBytes(*ignoredSent);
    };
    if (const auto* session = runtime_.sessions_.GetSession(sessionId);
        session && session->incomingZoneRequestUnknown && session->incomingZoneRequestId != ignoredIncoming &&
        (registrationGeneration == 0 || session->registrationGeneration == registrationGeneration))
    {
        return true;
    }
    if (std::any_of(zoneRequestOwners_.begin(), zoneRequestOwners_.end(), [&](const auto& owner)
                    {
                        return owner.request.sessionId == sessionId && !(owner.sent && ignored(owner.request)) &&
                               (registrationGeneration == 0 || owner.request.sessionGeneration == registrationGeneration);
                    }))
    {
        return true;
    }
    // Generation zero checks every registration before releasing a travel fence.
    const auto ownsRequest = [&](const auto& sends)
    {
        return std::any_of(sends.begin(), sends.end(), [&](const auto& message)
                           {
                               const auto& body = [&]() -> const bahamut::ipc::AnyMessage&
                               {
                                   if constexpr (requires { message.message; })
                                   {
                                       return message.message;
                                   }
                                   else
                                   {
                                       return message;
                                   }
                               }();
                               const auto* request = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&body);
                               return request != nullptr && request->sessionId == sessionId && !ignored(*request) &&
                                      (registrationGeneration == 0 || request->sessionGeneration == registrationGeneration);
                           });
    };
    for (const auto& bucket : runtime_.pendingSessionScopedBackendSends_)
    {
        // A hook can queue a request for a player other than its caller.
        if (ownsRequest(bucket.second))
        {
            return true;
        }
    }
    for (const auto* scope = runtime_.queuedZoneRequestScope_; scope != nullptr; scope = scope->previous_)
    {
        if (ownsRequest(scope->sends_))
        {
            return true;
        }
    }
    return false;
}

MapRuntimeResult MapRuntime::ProcessDrainPendingSends(std::uint32_t sessionId)
{
    MapRuntimeResult result;
    const auto       owner = pendingSessionSendScopes_.find(sessionId);
    if (owner != pendingSessionSendScopes_.end() && owner->second == CaptureMapSessionScope(sessions_, sessionId))
    {
        result.scope = owner->second;
    }
    result.clientSends = DrainPendingSessionSends(sessionId);
    StampClientPacketTargets(result.clientSends, sessionId);
    if (const auto scoped = pendingSessionScopedBackendSends_.find(sessionId); scoped != pendingSessionScopedBackendSends_.end())
    {
        const auto source = pendingSessionBackendScopes_.find(sessionId);
        if (source != pendingSessionBackendScopes_.end() && CaptureMapSessionScope(sessions_, sessionId) == source->second)
        {
            result.scopedBackendSends = std::move(scoped->second);
            if (result.scope.kind == bahamut::ipc::MessageScope::Invalid)
            {
                result.scope = source->second;
            }
        }
        pendingSessionBackendScopes_.erase(sessionId);
        pendingSessionScopedBackendSends_.erase(scoped);
        std::erase_if(result.scopedBackendSends, [&](const auto& envelope)
                      {
                          return envelope.scope.kind != bahamut::ipc::MessageScope::Peer &&
                                 CaptureMapSessionScope(sessions_, envelope.scope.sessionId) != envelope.scope;
                      });
        for (const auto& envelope : result.scopedBackendSends)
        {
            result.backendSends.push_back(envelope.message);
        }
    }
    return result;
}

void MapRuntime::QueuePendingBackendSends(std::uint32_t sessionId, const MapRuntimeResult& result, bool terminalOnly)
{
    const auto current = CaptureMapSessionScope(sessions_, sessionId);
    if (current.kind == bahamut::ipc::MessageScope::Session && current != result.scope)
    {
        return;
    }
    const auto previous = pendingSessionBackendScopes_.find(sessionId);
    if (previous != pendingSessionBackendScopes_.end() && previous->second != result.scope)
    {
        pendingSessionBackendScopes_.erase(sessionId);
        pendingSessionScopedBackendSends_.erase(sessionId);
    }
    pendingSessionBackendScopes_.insert_or_assign(sessionId, result.scope);
    auto&       sends    = pendingSessionScopedBackendSends_[sessionId];
    const auto& captured = terminalOnly ? result.scopedTerminalTradeCancels : result.scopedBackendSends;
    for (const auto& envelope : captured)
    {
        if (CaptureMapSessionScope(sessions_, envelope.scope.sessionId) == envelope.scope)
        {
            sends.push_back(envelope);
        }
    }
}

bahamut::ipc::IpcScope MapRuntimeMovement::CaptureZoneRequestResultScope(const bahamut::ipc::WorldError& message) const
{
    const auto owner = std::find_if(zoneRequestOwners_.begin(), zoneRequestOwners_.end(), [&](const auto& value)
                                    {
                                        return value.sent && value.request.sessionId == message.sessionId &&
                                               value.request.sessionGeneration == message.sessionGeneration && value.request.requestId == message.requestId &&
                                               value.request.airshipTransfer == message.airshipTransfer &&
                                               (!runtime_.admissionBarrierEnabled_ || value.request.admissionStatus == message.sourceAdmissionStatus);
                                    });
    return owner != zoneRequestOwners_.end() ? owner->scope : bahamut::ipc::IpcScope{};
}

MapRuntimeResult MapRuntimeMovement::ProcessWorldError(const bahamut::ipc::WorldError& message)
{
    MapRuntimeResult result;
    result.scope        = CaptureMapSessionScope(runtime_.sessions_, message.sessionId);
    MapSession* session = runtime_.sessions_.GetSession(message.sessionId);
    if (!runtime_.AuthorizeAdmissionTraffic(message.sessionId, message.admissionStatus) || !message.requestId.Valid())
    {
        return result;
    }
    if (message.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded && session &&
        (!runtime_.admissionBarrierEnabled_ || message.destinationAdmissionStatus == session->admissionStatus) &&
        session->incomingZoneRequestId == message.requestId && session->incomingZoneRequestContext == message.airshipTransfer && session->incomingZoneAdmissionSucceeded)
    {
        session->incomingZoneRequestUnknown = false;
    }
    const auto owner = std::find_if(zoneRequestOwners_.begin(), zoneRequestOwners_.end(), [&](const auto& value)
                                    {
                                        return value.sent && (!runtime_.admissionBarrierEnabled_ || value.request.admissionStatus == message.sourceAdmissionStatus) && value.request.sessionId == message.sessionId &&
                                               value.request.sessionGeneration == message.sessionGeneration && value.request.requestId == message.requestId &&
                                               value.request.airshipTransfer == message.airshipTransfer;
                                    });
    if (owner == zoneRequestOwners_.end())
    {
        if (session && session->registrationGeneration == message.sessionGeneration && session->pendingZoneRequestId == message.requestId &&
            session->pendingZoneRequestResult && bahamut::ipc::ToBytes(*session->pendingZoneRequestResult) == bahamut::ipc::ToBytes(message) &&
            bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer))
        {
            RejectAirshipTransfer(message);
        }
        return result;
    }
    const auto ownedOrigin = owner->origin;
    zoneRequestOwners_.erase(owner);
    if (message.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded)
    {
        if (session && session->registrationGeneration == message.sessionGeneration && session->pendingZoneRequestId == message.requestId)
        {
            session->pendingZoneTransferOrigin.reset();
            session->pendingZoneRequestId = {};
        }
        return result;
    }
    // A closed registration's error must not unwind the replacement session's transfer.
    if (session != nullptr && session->registrationGeneration != message.sessionGeneration)
    {
        ShowWarningFmt(
            "world error: stale zone change rejection ignored sessionId={} errorCode={} sessionGeneration={} currentGeneration={}",
            message.sessionId,
            message.errorCode,
            message.sessionGeneration,
            session->registrationGeneration);
        return result;
    }
    if (session && session->pendingZoneRequestId != message.requestId)
    {
        return result;
    }
    if (session)
    {
        session->pendingZoneRequestResult = message;
    }
    if (bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer))
    {
        RejectAirshipTransfer(message);
        return result;
    }
    if (session && AirshipTravelHeld(*session))
    {
        // A context-free error cannot show which request failed; fenced airship placement never restores from it.
        ShowWarningFmt(
            "world error: generic zone change error ignored during airship travel sessionId={} errorCode={}",
            message.sessionId,
            message.errorCode);
        return result;
    }
    const bool restores = session != nullptr && session->character.has_value() && ownedOrigin.has_value();
    ShowWarningFmt(
        "world error: zone change rejected sessionId={} errorCode={} restoring={}",
        message.sessionId,
        message.errorCode,
        restores ? "yes" : "no");
    if (!restores)
    {
        return result;
    }

    const MapPendingZoneTransferOrigin origin = *ownedOrigin;
    session->pendingZoneTransferOrigin.reset();
    session->pendingZoneRequestId  = {};
    CharacterCore& character       = *session->character;
    character.destinationZoneId    = origin.destinationZoneId;
    character.destinationSpawnType = origin.destinationSpawnType;

    // The move stages the restored fields for persistence.
    SameZoneMoveRuntimeResult moved = MovePlayerWithinZone(message.sessionId, origin.position);
    if (!moved.Succeeded())
    {
        character.position = origin.position;
        static_cast<void>(StagePositionPersistence(*session));
        return result;
    }
    result.clientSends = std::move(moved.clientSends);
    runtime_.Inventory().CancelSeparatedTrade(result, *session);
    return result;
}

void MapRuntime::QueueZoneInSendsForSession(
    MapRuntimeResult&   result,
    const std::uint32_t sessionId)
{
    if (result.zoneInClientSends.empty())
    {
        return;
    }

    StampClientPacketTargets(result.zoneInClientSends, sessionId);
    AppendPendingSessionSends(sessionId, std::move(result.zoneInClientSends), result.scope);
    result.zoneInClientSends.clear();
    // The splice indexes only describe a packet cycle's ordered stream.
    result.zoneInClientSendSegments.clear();
}

void MapRuntime::AppendPendingSessionSends(
    const std::uint32_t                sessionId,
    std::vector<protocol::SubPacket>&& sends)
{
    AppendPendingSessionSends(sessionId, std::move(sends), CaptureMapSessionScope(sessions_, sessionId));
}

void MapRuntime::AppendPendingSessionSends(
    const std::uint32_t sessionId, std::vector<protocol::SubPacket>&& sends, const bahamut::ipc::IpcScope& scope)
{
    if (sends.empty())
    {
        return;
    }
    // A trust has no client to drain the bucket.
    if (const MapSession* target = sessions_.GetSession(sessionId); target != nullptr && target->isClientless)
    {
        return;
    }

    const auto currentScope = CaptureMapSessionScope(sessions_, sessionId);
    if ((scope.kind == bahamut::ipc::MessageScope::Session || currentScope.kind == bahamut::ipc::MessageScope::Session) && currentScope != scope)
    {
        return;
    }
    const auto owner = pendingSessionSendScopes_.find(sessionId);
    if (owner != pendingSessionSendScopes_.end() && owner->second != scope)
    {
        pendingSessionSendScopes_.erase(sessionId);
        pendingSessionSends_.erase(sessionId);
    }
    pendingSessionSendScopes_.insert_or_assign(sessionId, scope);

    std::vector<protocol::SubPacket>& bucket = pendingSessionSends_[sessionId];
    bucket.insert(
        bucket.end(),
        std::make_move_iterator(sends.begin()),
        std::make_move_iterator(sends.end()));
}

void MapRuntime::FanStatusToParty(
    const std::uint32_t                     actorId,
    const std::vector<protocol::SubPacket>& sends,
    const std::uint32_t                     skipSessionId)
{
    if (sends.empty())
    {
        return;
    }
    const MapSession* owner = sessions_.FindSessionByCharacterId(actorId);
    if (owner == nullptr || !owner->currentParty.has_value())
    {
        return;
    }
    // The stat sheet and a movement hold are the holder's alone.
    std::vector<protocol::SubPacket> shared = sends;
    std::erase_if(shared, [owner](const protocol::SubPacket& packet)
                  {
                      return protocol::map::IsSetActorPropertyTarget(packet, protocol::map::kCharaBattleParameterName) ||
                             protocol::map::IsSetActorPropertyTarget(packet, kPlayerConsoleTrayTarget) ||
                             (packet.header.targetId == owner->sessionId &&
                              packet.GameOpcode() == static_cast<std::uint16_t>(protocol::MapServerOpcode::SetActorSpeed));
                  });
    for (const std::uint32_t memberActorId : owner->currentParty->memberActorIds)
    {
        if (memberActorId == actorId)
        {
            continue;
        }
        const MapSession* member = sessions_.FindSessionByCharacterId(memberActorId);
        if (member == nullptr || (skipSessionId != 0U && member->sessionId == skipSessionId))
        {
            continue;
        }
        // A trust is hidden from a member until it streams in, and a client drops
        // status packets about an actor it does not hold.
        if (owner->isClientless && std::find(member->knownPlayerActorIds.begin(), member->knownPlayerActorIds.end(), actorId) ==
                                       member->knownPlayerActorIds.end())
        {
            continue;
        }
        AppendPendingSessionSends(member->sessionId, { shared.begin(), shared.end() });
    }
}

std::vector<protocol::SubPacket> MapRuntime::DrainPendingSessionSends(
    const std::uint32_t sessionId)
{
    std::vector<protocol::SubPacket> drained;
    const auto                       found = pendingSessionSends_.find(sessionId);
    if (found != pendingSessionSends_.end())
    {
        const auto owner = pendingSessionSendScopes_.find(sessionId);
        if (owner != pendingSessionSendScopes_.end() &&
            (owner->second.kind != bahamut::ipc::MessageScope::Session || owner->second == CaptureMapSessionScope(sessions_, sessionId)))
        {
            drained = std::move(found->second);
        }
        pendingSessionSends_.erase(found);
        pendingSessionSendScopes_.erase(sessionId);
    }

    return drained;
}

bool MapRuntime::HasPendingSessionSends(const std::uint32_t sessionId) const
{
    const auto found = pendingSessionSends_.find(sessionId);
    return found != pendingSessionSends_.end() && !found->second.empty();
}

bool MapRuntime::IsWithinAreaOfInterest(
    const CharacterPosition& source,
    const std::uint32_t      sessionId) const
{
    const MapPlayer* player = players_.GetPlayer(sessionId);
    if (player == nullptr)
    {
        return false;
    }

    const double deltaX = player->position.x - source.x;
    const double deltaZ = player->position.z - source.z;
    return (deltaX * deltaX + deltaZ * deltaZ) <=
           (kAreaOfInterestRadiusYalms * kAreaOfInterestRadiusYalms);
}

MapBroadcastScope MapRuntime::SessionBroadcastScope(const MapSession& session) const
{
    if (!session.character.has_value())
    {
        return MapBroadcastScope{};
    }

    const CharacterCore& character = *session.character;
    return MapBroadcastScope{ character.currentPrivateArea,
                              character.currentPrivateAreaType,
                              character.currentContentInstanceId,
                              PeerContentGroupId(session) };
}

bool MapRuntime::ReceivesBroadcastScope(
    const std::uint32_t      sessionId,
    const MapBroadcastScope& senderScope) const
{
    const MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        // Harness rows: RegisterZonePlayer adds players_ entries with no
        // session behind them. They carry no instance stamp and no load state,
        // so this is the one receiver path with no load gate.
        const MapPlayer*                 player = players_.GetPlayer(sessionId);
        const std::optional<std::string> receiverArea =
            player != nullptr ? player->privateArea : std::nullopt;
        const std::uint32_t receiverAreaType = player != nullptr ? player->privateAreaType : 0U;
        return receiverArea == senderScope.privateArea &&
               receiverAreaType == senderScope.privateAreaType &&
               senderScope.contentInstanceId == 0;
    }

    // Mid-load and mid-reposition clients hold no actor table the traffic can
    // name. Peer visibility and emote fan-outs gate on the same pair.
    if (!session->zoneInComplete || session->updatesLocked)
    {
        return false;
    }

    if (senderScope.contentGroupId.has_value() &&
        *senderScope.contentGroupId != PeerContentGroupId(*session))
    {
        return false;
    }

    const CharacterCore& character = *session->character;
    return character.currentPrivateArea == senderScope.privateArea &&
           character.currentPrivateAreaType == senderScope.privateAreaType &&
           character.currentContentInstanceId == senderScope.contentInstanceId;
}

std::vector<std::uint32_t> MapRuntime::ResolveBroadcastAudience(
    const std::uint32_t                    zoneId,
    const MapBroadcastScope&               senderScope,
    const std::uint32_t                    excludeSessionId,
    const std::optional<CharacterPosition> sourcePosition,
    const std::uint32_t                    sourceActorId) const
{
    std::vector<std::uint32_t> zoneSessionIds    = players_.SessionsInZone(zoneId);
    bool                       addedRetainedPeer = false;
    if (HasSeamlessPeerRetentionForActor(sourceActorId))
    {
        const auto* source = sessions_.FindSessionByCharacterId(sourceActorId);
        if (source != nullptr && source->zoneId == zoneId)
        {
            for (const auto& retention : seamlessPeerRetentions_)
            {
                const auto* identity = retention.first.actorId == sourceActorId ? &retention.second : retention.second.actorId == sourceActorId ? &retention.first
                                                                                                                                                : nullptr;
                const auto* peer     = identity != nullptr ? sessions_.GetSession(identity->sessionId) : nullptr;
                if (peer != nullptr && peer->zoneId != zoneId && HasRetainedSeamlessPeer(*source, *peer))
                {
                    zoneSessionIds.push_back(peer->sessionId);
                    addedRetainedPeer = true;
                }
            }
        }
    }

    std::vector<std::uint32_t> broadcastAudience;
    broadcastAudience.reserve(zoneSessionIds.size());
    for (const std::uint32_t sessionId : zoneSessionIds)
    {
        if (sessionId == excludeSessionId)
        {
            continue;
        }
        if (sourcePosition.has_value() && !IsWithinAreaOfInterest(*sourcePosition, sessionId))
        {
            continue;
        }
        if (!ReceivesBroadcastScope(sessionId, senderScope))
        {
            continue;
        }
        broadcastAudience.push_back(sessionId);
    }

    if (addedRetainedPeer)
    {
        std::sort(broadcastAudience.begin(), broadcastAudience.end());
        broadcastAudience.erase(std::unique(broadcastAudience.begin(), broadcastAudience.end()), broadcastAudience.end());
    }
    return broadcastAudience;
}

void MapRuntime::MirrorPeerVisibleSends(
    const std::uint32_t                  sessionId,
    std::span<const protocol::SubPacket> sends)
{
    const MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr || !session->character.has_value() || !session->zoneInComplete || sends.empty())
    {
        return;
    }

    constexpr std::string_view       kForAll = "ForAll";
    std::vector<protocol::SubPacket> mirrored;
    // A trust's result can carry another player's own state (a heal's hp write). That player's
    // client would have no other source for it, since the trust has no client to show it.
    std::vector<std::pair<std::uint32_t, protocol::SubPacket>> affected;
    for (const protocol::SubPacket& packet : sends)
    {
        if (packet.header.targetId != 0 && packet.header.targetId != sessionId)
        {
            continue;
        }
        const std::uint32_t        sourceId       = packet.header.sourceId;
        const MapContentAreaState* area           = FindCurrentContentArea(*session, session->zoneId);
        const bool                 contentActor   = area != nullptr &&
                                                    std::find(area->spawnedActorIds.begin(), area->spawnedActorIds.end(), sourceId) !=
                                                        area->spawnedActorIds.end();
        const MapSession*          affectedPlayer = nullptr;
        if (session->isClientless && sourceId != session->character->id)
        {
            affectedPlayer = sessions_.FindSessionByCharacterId(sourceId);
            if (affectedPlayer != nullptr &&
                (affectedPlayer->isClientless || !affectedPlayer->zoneInComplete || affectedPlayer->zoneId != session->zoneId))
            {
                affectedPlayer = nullptr;
            }
        }
        if (sourceId != session->character->id && mobs_.Get(sourceId) == nullptr && !contentActor && affectedPlayer == nullptr)
        {
            continue;
        }
        const std::optional<std::uint16_t> opcode = packet.GameOpcode();
        if (!opcode.has_value())
        {
            continue;
        }
        using protocol::MapServerOpcode;
        const auto is = [&opcode](MapServerOpcode candidate)
        {
            return *opcode == static_cast<std::uint16_t>(candidate);
        };
        bool visible = is(MapServerOpcode::SetActorState) || is(MapServerOpcode::CommandResultX01) ||
                       is(MapServerOpcode::CommandResultX10) || is(MapServerOpcode::CommandResultX18) ||
                       is(MapServerOpcode::CommandResultX00) || is(MapServerOpcode::Unknown0xDA) ||
                       is(MapServerOpcode::SetActorSubStat) || is(MapServerOpcode::ChocoboGrade) ||
                       is(MapServerOpcode::SetCurrentMountGoobbue) ||
                       (is(MapServerOpcode::SetActorSpeed) && sourceId == session->character->id);
        if (!visible && is(MapServerOpcode::SetActorProperty))
        {
            const auto& payload = packet.payload;
            visible             = std::search(payload.begin(), payload.end(), kForAll.begin(), kForAll.end()) != payload.end();
        }
        if (!visible)
        {
            continue;
        }
        protocol::SubPacket copy = packet;
        if (affectedPlayer != nullptr)
        {
            copy.header.targetId = affectedPlayer->sessionId;
            affected.emplace_back(affectedPlayer->sessionId, std::move(copy));
            continue;
        }
        copy.header.targetId = 0;
        mirrored.push_back(std::move(copy));
    }
    for (auto& [recipient, packet] : affected)
    {
        std::vector<protocol::SubPacket> single;
        single.push_back(std::move(packet));
        AppendPendingSessionSends(recipient, std::move(single));
    }
    if (mirrored.empty())
    {
        return;
    }

    if (session->isClientless)
    {
        // A viewer that has not spawned the trust cannot resolve its actor id in these packets.
        std::vector<std::uint32_t> audience = ResolveBroadcastAudience(
            session->zoneId,
            SessionBroadcastScope(*session),
            sessionId,
            session->character->position,
            session->character->id);
        std::erase_if(
            audience,
            [this, trustActorId = session->character->id](const std::uint32_t viewerId)
            {
                const MapSession* viewer = sessions_.GetSession(viewerId);
                return viewer == nullptr ||
                       std::find(viewer->knownPlayerActorIds.begin(), viewer->knownPlayerActorIds.end(), trustActorId) ==
                           viewer->knownPlayerActorIds.end();
            });
        BroadcastToZoneAudience(session->zoneId, std::move(mirrored), std::move(audience));
        return;
    }

    BroadcastToZone(
        session->zoneId,
        std::move(mirrored),
        sessionId,
        session->character->position,
        SessionBroadcastScope(*session));
}

void MapRuntime::BroadcastToZoneAudience(
    const std::uint32_t              zoneId,
    std::vector<protocol::SubPacket> packets,
    std::vector<std::uint32_t>       audience)
{
    if (packets.empty())
    {
        return;
    }

    DispatchZoneBatch(
        players_.SessionsInZone(zoneId), audience, 0, std::move(packets));
}

void MapRuntime::BroadcastToZone(
    const std::uint32_t                    zoneId,
    std::vector<protocol::SubPacket>       packets,
    const std::uint32_t                    excludeSessionId,
    const std::optional<CharacterPosition> sourcePosition,
    const MapBroadcastScope&               senderScope)
{
    if (packets.empty())
    {
        return;
    }

    const std::vector<std::uint32_t> zoneSessionIds = players_.SessionsInZone(zoneId);
    if (zoneSessionIds.empty())
    {
        return;
    }

    auto audience = ResolveBroadcastAudience(zoneId, senderScope, excludeSessionId, sourcePosition);
    if (seamlessPeerRetentions_.empty())
    {
        DispatchZoneBatch(zoneSessionIds, audience, excludeSessionId, std::move(packets));
        return;
    }
    const auto nowMillis = SeamlessPeerRetentionNowMillis();
    if (std::none_of(seamlessPeerRetentions_.begin(), seamlessPeerRetentions_.end(), [nowMillis](const auto& retention)
                     {
                         return !retention.invalidated && nowMillis < retention.expiresAtMillis;
                     }))
    {
        DispatchZoneBatch(zoneSessionIds, audience, excludeSessionId, std::move(packets));
        return;
    }
    std::vector<std::uint32_t> playerSourceIds;
    for (const auto& packet : packets)
    {
        if (packet.header.targetId == 0 && canBroadcastToRetainedPeer(packet) && HasSeamlessPeerRetentionForActor(packet.header.sourceId))
        {
            playerSourceIds.push_back(packet.header.sourceId);
        }
    }
    std::sort(playerSourceIds.begin(), playerSourceIds.end());
    playerSourceIds.erase(std::unique(playerSourceIds.begin(), playerSourceIds.end()), playerSourceIds.end());
    if (playerSourceIds.empty())
    {
        DispatchZoneBatch(zoneSessionIds, audience, excludeSessionId, std::move(packets));
        return;
    }

    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> playerAudiences;
    for (const auto actorId : playerSourceIds)
    {
        auto sourceAudience = ResolveBroadcastAudience(zoneId, senderScope, excludeSessionId, sourcePosition, actorId);
        if (sourceAudience.size() > audience.size())
        {
            playerAudiences.emplace(actorId, std::move(sourceAudience));
        }
    }
    if (playerAudiences.empty())
    {
        DispatchZoneBatch(zoneSessionIds, audience, excludeSessionId, std::move(packets));
        return;
    }
    // A mixed-source batch must not expose unknown actors to a retained peer.
    for (auto& packet : packets)
    {
        const auto                       sourceAudience = canBroadcastToRetainedPeer(packet) ? playerAudiences.find(packet.header.sourceId) : playerAudiences.end();
        std::vector<protocol::SubPacket> packetBatch;
        packetBatch.push_back(std::move(packet));
        DispatchZoneBatch(zoneSessionIds, sourceAudience == playerAudiences.end() ? audience : sourceAudience->second, excludeSessionId, std::move(packetBatch));
    }
}

void MapRuntime::DispatchZoneBatch(
    const std::vector<std::uint32_t>& zoneSessionIds,
    const std::vector<std::uint32_t>& broadcastAudience,
    const std::uint32_t               excludeSessionId,
    std::vector<protocol::SubPacket>  packets)
{
    std::unordered_map<std::uint32_t, std::vector<protocol::SubPacket>> perSession;
    for (protocol::SubPacket& packet : packets)
    {
        if (packet.header.targetId != 0)
        {
            const std::uint32_t target = packet.header.targetId;
            if (target == excludeSessionId)
            {
                continue;
            }
            const bool inZone = std::find(
                                    zoneSessionIds.begin(), zoneSessionIds.end(), target) != zoneSessionIds.end();
            if (!inZone)
            {
                continue;
            }
            perSession[target].push_back(std::move(packet));
        }
        else
        {
            for (const std::uint32_t sessionId : broadcastAudience)
            {
                perSession[sessionId].push_back(packet);
            }
        }
    }

    for (auto& entry : perSession)
    {
        AppendPendingSessionSends(entry.first, std::move(entry.second));
    }
}

namespace
{

bahamut::ipc::AdmissionId newAdmissionId()
{
    std::random_device        random;
    bahamut::ipc::AdmissionId id;
    do
    {
        id = { (static_cast<std::uint64_t>(random()) << 32) | random(), (static_cast<std::uint64_t>(random()) << 32) | random() };
    } while (!id.Valid());
    return id;
}

} // namespace

void MapRuntime::ConfigureAdmissionBarrier(std::function<bool()> writerOwned)
{
    admissionBarrierEnabled_ = true;
    admissionWriterOwned_    = std::move(writerOwned);
    mapIncarnation_          = newAdmissionId();
    characterEnds_.clear();
}

void MapRuntime::EnableCharacterSessionOwnership()
{
    characterSessionOwnershipEnabled_ = true;
}

bool MapRuntime::AdmissionBarrierEnabled() const
{
    return admissionBarrierEnabled_;
}

bool MapRuntime::AdmissionWriterOwned() const
{
    // Cached flag only: callers run on IPC egress paths and must not query the database.
    return admissionBarrierEnabled_ && admissionWriterOwned_ && admissionWriterOwned_();
}

bool MapRuntime::AuthorizeAdmissionTraffic(std::uint32_t sessionId, const bahamut::ipc::AdmissionStatus& admissionStatus) const
{
    if (!admissionBarrierEnabled_)
    {
        return true;
    }
    if (!admissionStatus.Valid())
    {
        // A session admitted without the barrier holds no grant, so its traffic carries none.
        const auto* session = sessions_.GetSession(sessionId);
        return !session || !session->admissionStatus.Valid();
    }
    const auto found = characterEnds_.find(sessionId);
    return admissionStatus.incarnation == mapIncarnation_ && found != characterEnds_.end() &&
           found->second.ready && found->second.grant == admissionStatus.grant;
}

std::optional<bahamut::ipc::MapAdmissionChallenge> MapRuntime::QueryAdmission(const bahamut::ipc::MapAdmissionQuery& query)
{
    if (!query.sessionId || !query.barrier.Valid() || !AdmissionWriterOwned())
    {
        return std::nullopt;
    }
    auto& sessionEnd = characterEnds_[query.sessionId];
    if (!sessionEnd.challenge.Valid())
    {
        sessionEnd.challenge = newAdmissionId();
    }
    const auto                                challenge = sessionEnd.accepted && sessionEnd.barrier == query.barrier ? sessionEnd.consumedChallenge : sessionEnd.challenge;
    const bahamut::ipc::MapAdmissionChallenge reply{ query.sessionId, query.barrier, mapIncarnation_, challenge };
    return AdmissionWriterOwned() ? std::optional(reply) : std::nullopt;
}

std::optional<bahamut::ipc::MapAdmissionState> MapRuntime::ConfirmAdmission(const bahamut::ipc::MapAdmissionConfirm& confirm)
{
    if (!admissionBarrierEnabled_ || !confirm.sessionId || !confirm.barrier.Valid())
    {
        return std::nullopt;
    }
    bahamut::ipc::MapAdmissionState reply{ confirm.sessionId, confirm.barrier, mapIncarnation_ };
    const auto                      found = characterEnds_.find(confirm.sessionId);
    if (confirm.incarnation != mapIncarnation_ || found == characterEnds_.end())
    {
        return AdmissionWriterOwned() ? std::optional(reply) : std::nullopt;
    }
    auto& sessionEnd = found->second;
    if (sessionEnd.accepted && sessionEnd.barrier == confirm.barrier)
    {
        if (sessionEnd.consumedChallenge != confirm.challenge)
        {
            return AdmissionWriterOwned() ? std::optional(reply) : std::nullopt;
        }
    }
    else
    {
        if (!confirm.challenge.Valid() || sessionEnd.challenge != confirm.challenge ||
            std::find(sessionEnd.supersededBarriers.begin(), sessionEnd.supersededBarriers.end(), confirm.barrier) != sessionEnd.supersededBarriers.end())
        {
            return AdmissionWriterOwned() ? std::optional(reply) : std::nullopt;
        }
        if (sessionEnd.accepted)
        {
            sessionEnd.supersededBarriers.push_back(sessionEnd.barrier);
        }
        sessionEnd.barrier                     = confirm.barrier;
        sessionEnd.consumedChallenge           = confirm.challenge;
        sessionEnd.challenge                   = newAdmissionId();
        sessionEnd.grant                       = {};
        sessionEnd.worldRegistrationGeneration = 0;
        sessionEnd.accepted                    = true;
        sessionEnd.ready                       = false;
        sessionEnd.grantUsed                   = false;
        sessionEnd.worldIncarnation            = confirm.worldIncarnation;
        // Revocation precedes every callback. An exact retry never resets loginConsumed.
        sessionEnd.loginConsumed = true;
        sessionEnd.loginEnded    = true;
    }
    if (!AdmissionWriterOwned())
    {
        return std::nullopt;
    }
    reply.accepted = true;
    if (!sessionEnd.ready && operationDepth_ == 0 && !sessionEnd.draining)
    {
        sessionEnd.draining = true;
        const bool closed   = DrainAdmissionCharacter(confirm.sessionId, sessionEnd);
        sessionEnd.draining = false;
        if (closed && AdmissionWriterOwned() && !sessionEnd.ready && sessionEnd.barrier == confirm.barrier && sessionEnd.consumedChallenge == confirm.challenge)
        {
            sessionEnd.grant         = newAdmissionId();
            sessionEnd.ready         = true;
            sessionEnd.loginConsumed = false;
            sessionEnd.loginEnded    = false;
            sessionEnd.initialLogin.reset();
        }
    }
    for (const auto& owner : Movement().zoneRequestOwners_)
    {
        if (owner.sent && owner.request.sessionId == confirm.sessionId)
        {
            reply.publishedRequests.push_back(owner.request);
        }
    }
    if (sessionEnd.barrier != confirm.barrier || sessionEnd.consumedChallenge != confirm.challenge)
    {
        reply.accepted = false;
        return AdmissionWriterOwned() ? std::optional(reply) : std::nullopt;
    }
    reply.ready = sessionEnd.ready;
    reply.grant = sessionEnd.ready ? sessionEnd.grant : bahamut::ipc::AdmissionId{};
    return AdmissionWriterOwned() ? std::optional(reply) : std::nullopt;
}

bool MapRuntime::BarrierHoldsCharacter(const CharacterSessionEnd& sessionEnd)
{
    return sessionEnd.accepted && !sessionEnd.grantUsed;
}

void MapRuntime::ObserveWorldIncarnation(const bahamut::ipc::AdmissionId& incarnation)
{
    if (!admissionBarrierEnabled_ || !incarnation.Valid())
    {
        return;
    }
    for (auto sessionEnd = characterEnds_.begin(); sessionEnd != characterEnds_.end();)
    {
        auto& value = sessionEnd->second;
        if (!value.worldIncarnation.Valid() || value.worldIncarnation == incarnation || value.draining)
        {
            ++sessionEnd;
            continue;
        }
        // The restarted World holds no grant. The session it backed continues
        // as a normal session that the new World can end or replace.
        if (auto* session = sessions_.GetSession(sessionEnd->first);
            session && session->admissionStatus.Valid() && session->admissionStatus.grant == value.grant)
        {
            session->admissionStatus = {};
        }
        sessionEnd = characterEnds_.erase(sessionEnd);
    }
}

void MapRuntime::ReleaseAdmission(const bahamut::ipc::MapAdmissionRelease& message)
{
    const auto found = characterEnds_.find(message.sessionId);
    if (!admissionBarrierEnabled_ || message.incarnation != mapIncarnation_ || found == characterEnds_.end())
    {
        return;
    }
    const auto& sessionEnd = found->second;
    // Only the named barrier, and only while no session holds its grant.
    if (sessionEnd.accepted && sessionEnd.barrier == message.barrier && !sessionEnd.grantUsed && !sessionEnd.draining &&
        !sessions_.Contains(message.sessionId) && RetainedSessionEnd(message.sessionId) == nullptr)
    {
        characterEnds_.erase(found);
    }
}

std::vector<bahamut::ipc::MapAdmissionState> MapRuntime::IdleAdmissionHolds() const
{
    std::vector<bahamut::ipc::MapAdmissionState> holds;
    // Admission replies leave only while this Map owns its writer.
    if (!AdmissionWriterOwned())
    {
        return holds;
    }
    for (const auto& [sessionId, sessionEnd] : characterEnds_)
    {
        // The same conditions under which ReleaseAdmission erases the hold.
        if (BarrierHoldsCharacter(sessionEnd) && !sessionEnd.draining && !sessions_.Contains(sessionId) && RetainedSessionEnd(sessionId) == nullptr)
        {
            bahamut::ipc::MapAdmissionState hold{ sessionId, sessionEnd.barrier, mapIncarnation_, true, sessionEnd.ready };
            hold.grant = sessionEnd.ready ? sessionEnd.grant : bahamut::ipc::AdmissionId{};
            // As a confirm reply would, so World's record of published work stays whole.
            for (const auto& owner : Movement().zoneRequestOwners_)
            {
                if (owner.sent && owner.request.sessionId == sessionId)
                {
                    hold.publishedRequests.push_back(owner.request);
                }
            }
            holds.push_back(std::move(hold));
        }
    }
    return holds;
}

void MapRuntime::ClosePublishedAdmission(const bahamut::ipc::MapAdmissionClosePublished& message)
{
    const auto found = characterEnds_.find(message.sessionId);
    if (!AdmissionWriterOwned() || message.incarnation != mapIncarnation_ || found == characterEnds_.end() ||
        !found->second.accepted || found->second.barrier != message.barrier || found->second.ready)
    {
        return;
    }
    for (const auto& request : message.requests)
    {
        if (request.sessionId != message.sessionId)
        {
            continue;
        }
        // World echoes exact publication, after every configured member accepted revocation.
        const auto erased = std::erase_if(Movement().zoneRequestOwners_, [&](const auto& owner)
                                          {
                                              return owner.sent && bahamut::ipc::ToBytes(owner.request) == bahamut::ipc::ToBytes(request);
                                          });
        if (auto* session = sessions_.GetSession(message.sessionId);
            erased != 0 && session && session->registrationGeneration == request.sessionGeneration && session->pendingZoneRequestId == request.requestId)
        {
            session->pendingZoneRequestId = {};
            session->pendingZoneTransferOrigin.reset();
        }
    }
}

bool MapRuntime::DrainAdmissionCharacter(std::uint32_t sessionId, CharacterSessionEnd& sessionEnd)
{
    if (operationDepth_ || outerGenericVars_ || Movement().inFlightSessionBegins_.contains(sessionId))
    {
        return false;
    }
    const OperationScope       operation(*this);
    std::vector<std::uint64_t> unsentGenerations;
    for (const auto& owner : Movement().zoneRequestOwners_)
    {
        if (!owner.sent && owner.request.sessionId == sessionId)
        {
            unsentGenerations.push_back(owner.request.sessionGeneration);
        }
    }
    for (const auto generation : unsentGenerations)
    {
        Movement().DropQueuedZoneRequests(sessionId, generation);
    }
    if (!Inventory().SettleResourceMedicineForAdmission(sessionId) || !Inventory().RecoverSynthesis(sessionId) ||
        !SettleNormalLootForAdmission(sessionId) || !Inventory().SettleMateriaConversionForAdmission(sessionId))
    {
        return false;
    }
    MapRuntimeResult reload;
    if (!Inventory().ReloadFoodUse(reload, sessionId) ||
        (luaRuntime_ && !luaRuntime_->LocalGuildleveDefinitions().empty() && !CloseLocalGuildleveCraftsForAdmission(sessionId)))
    {
        return false;
    }
    for (const auto& [id, claim] : allSaintsWakeClaims_)
    {
        static_cast<void>(id);
        if (claim.request.characterId == sessionId && (claim.before || claim.after ||
                                                       claim.resultCode == InventorySaveResult::Unknown || (claim.granted && !claim.published)))
        {
            return false;
        }
    }
    if (attributeMedicineExpiries_.contains(sessionId))
    {
        return false;
    }
    // A ranking can issue a future award even while no NormalLootRecord exists.
    for (const auto& [id, record] : partyLoot_)
    {
        static_cast<void>(id);
        if (std::any_of(record->responses.Participants().begin(), record->responses.Participants().end(), [&](const auto& member)
                        {
                            return member.characterId == sessionId;
                        }))
        {
            return false;
        }
    }
    for (const auto& [id, record] : normalLoot_)
    {
        static_cast<void>(id);
        if ((record->characterId == sessionId || record->crystalCandidates.contains(sessionId) ||
             std::find(record->partyCandidates.begin(), record->partyCandidates.end(), sessionId) != record->partyCandidates.end()) &&
            record->transaction->sharedStatus->status != NormalLootStatus::Terminal)
        {
            return false;
        }
    }
    for (const auto& [mobId, eligibility] : partyCrystalEligibility_)
    {
        static_cast<void>(mobId);
        if (eligibility.eligibleMembers.contains(sessionId))
        {
            return false;
        }
    }
    auto* session = sessions_.GetSession(sessionId);
    if (session)
    {
        if (session->airshipInventoryStatus != AirshipInventoryStatus::Current || session->pendingAirshipTransaction || (session->airshipTravel && session->airshipTravel->transaction) || session->pendingRetainerTransfer ||
            session->guildleveRewardReloadPending || session->guildleveRewardSaving || session->guildleveInteractionSaving || session->guildleveTerminalSaving ||
            session->guildleveGatherSaving || session->pendingGuildleveGatherAction || session->pendingGuildleveHelperGather || session->guildleveItemReloadPending ||
            session->questOutcomeSaving || session->questOutcomeReload || session->allSaintsWakeInventorySaving || session->allSaintsWakeInventoryUnknown ||
            session->playerTitleSelectionHeld || session->genericVarsUnknown || session->foodUseSaving || session->craftingFacilitySaving || session->craftingFacilityReloadPending)
        {
            return false;
        }
        MapLuaRuntimeStatus status;
        status.sessionId         = sessionId;
        status.characterId       = session->ActorId();
        status.sessionGeneration = session->registrationGeneration;
        status.zoneId            = session->zoneId;
        if (!FinishGuildleveAreaBeforeExit(reload, status, *session))
        {
            return false;
        }
        session = sessions_.GetSession(sessionId);
        if (!session)
        {
            return false;
        }
        sessionEnd.registrationGeneration = session->registrationGeneration;
        Movement().DropQueuedZoneRequests(sessionId, session->registrationGeneration);
        if (session->incomingZoneRequestId.Valid())
        {
            auto& dropped = Movement().droppedIncomingZoneRequests_[sessionId];
            if (std::find(dropped.begin(), dropped.end(), session->incomingZoneRequestId) == dropped.end())
            {
                dropped.push_back(session->incomingZoneRequestId);
            }
            session->incomingZoneRequestUnknown = false;
        }
        if (Movement().HasQueuedZoneRequest(sessionId, 0))
        {
            return false;
        }
        const auto               admissionStatus = session->admissionStatus;
        bahamut::ipc::SessionEnd end{ sessionId };
        end.worldRegistrationGeneration = session->worldRegistrationGeneration;
        end.airshipTransfer             = session->airshipTravel ? session->airshipTravel->context : bahamut::ipc::AirshipTransferContext{};
        end.admissionStatus             = admissionStatus;
        if (const auto* retained = RetainedSessionEnd(sessionId))
        {
            end = retained->message;
        }
        const auto result = ProcessSessionEnd(end);
        if (result.error != MapRuntimeError::None)
        {
            return false;
        }
        session = sessions_.GetSession(sessionId);
        if (session)
        {
            // Native content teardown ran above; exact forced sessionEnd closes suspended registration.
            if (session->contentParticipation || std::any_of(session->contentAreas.begin(), session->contentAreas.end(), [](const auto& area)
                                                             {
                                                                 return !area.isFinished || !area.participants.empty();
                                                             }) ||
                !sessions_.RemoveExact(sessionId, sessionEnd.registrationGeneration, admissionStatus))
            {
                return false;
            }
        }
    }
    if (const auto* retained = RetainedSessionEnd(sessionId))
    {
        if (retained->saving || !retained->plan)
        {
            return false;
        }
        // A successful retry erases the record, so it must not own the message.
        const auto message = retained->message;
        const auto retry   = ProcessSessionEnd(message);
        if (retry.error != MapRuntimeError::None || RetainedSessionEnd(sessionId) != nullptr)
        {
            return false;
        }
    }
    for (const auto& [id, record] : Inventory().resourceMedicines_)
    {
        static_cast<void>(id);
        const bool participant = record->transaction.before.id == sessionId || (record->tonic && record->tonic->pending.characterId == sessionId) ||
                                 (record->transaction.friendlyStatusEffect && record->transaction.friendlyStatusEffect->characterId == sessionId) || (record->transaction.cleanse && record->transaction.cleanse->characterId == sessionId);
        if (participant && !record->published && record->transaction.state != ResourceMedicineState::Refused &&
            !(record->actionEnded && record->sourceSettled && record->recipientSettled))
        {
            return false;
        }
    }
    if (attributeMedicineExpiries_.contains(sessionId))
    {
        return false;
    }
    if (const auto conversion = Inventory().materiaConversions_.find(sessionId);
        conversion != Inventory().materiaConversions_.end() && conversion->second->transaction.status != MateriaConversionStatus::Terminal)
    {
        return false;
    }
    for (const auto& [name, record] : normalLoot_)
    {
        static_cast<void>(name);
        if ((record->characterId == sessionId || record->crystalCandidates.contains(sessionId) ||
             std::find(record->partyCandidates.begin(), record->partyCandidates.end(), sessionId) != record->partyCandidates.end()) &&
            record->transaction->sharedStatus->status != NormalLootStatus::Terminal)
        {
            return false;
        }
    }
    for (const auto& [id, record] : partyLoot_)
    {
        static_cast<void>(id);
        if (std::any_of(record->responses.Participants().begin(), record->responses.Participants().end(), [&](const auto& member)
                        {
                            return member.characterId == sessionId;
                        }))
        {
            return false;
        }
    }
    for (const auto& [mobId, eligibility] : partyCrystalEligibility_)
    {
        static_cast<void>(mobId);
        if (eligibility.eligibleMembers.contains(sessionId))
        {
            return false;
        }
    }
    if (std::any_of(allSaintsWakeClaims_.begin(), allSaintsWakeClaims_.end(), [&](const auto& entry)
                    {
                        const auto& claim = entry.second;
                        return claim.request.characterId == sessionId && (claim.before || claim.after || claim.resultCode == InventorySaveResult::Unknown);
                    }))
    {
        return false;
    }
    if (sessions_.Contains(sessionId) || Movement().HasQueuedZoneRequest(sessionId, 0) || pendingParticipantReturns_.contains(sessionId) || Inventory().synthesisReloads_.contains(sessionId) || RetainedSessionEnd(sessionId) != nullptr)
    {
        return false;
    }
    // Absent stable Pending placement is cleared without any booking or position write.
    Movement().dirtyPositionSlots_.erase(sessionId);
    Movement().airshipPositionFences_.erase(sessionId);
    owedSessionEnds_.erase(sessionId);
    pendingSessionSendScopes_.erase(sessionId);
    pendingSessionSends_.erase(sessionId);
    pendingSessionBackendScopes_.erase(sessionId);
    pendingSessionScopedBackendSends_.erase(sessionId);
    return true;
}

namespace runtime_detail
{

// Delay from the Return zone-in to the KO'd player's get-up.
inline constexpr std::uint64_t kReturnReviveDelayMs = 1500U;

// Delay from a loaded zone-in to the Guildleve tracker redraw [CALIBRATION].
inline constexpr std::uint64_t kGuildleveTrackerRefreshDelayMs = 3000U;

} // namespace runtime_detail

namespace runtime_detail
{

[[nodiscard]] bool ApplyZoneInStateForSave(
    MapRuntimeResult&                  result,
    MapSession&                        session,
    const ZoneInDispatchRuntimeAction& action)
{
    if (!session.character.has_value())
    {
        result.error = MapRuntimeError::MissingCharacter;
        return false;
    }

    if (session.zoneId != action.zoneId)
    {
        session.activeBattleCommand.ClearPendingPlayerCommand();
    }
    session.zoneId      = action.zoneId;
    session.needsZoneIn = false;
    MoveCharacterToZone(session, action.zoneId);
    session.character->destinationZoneId    = 0;
    session.character->destinationSpawnType = 0;
    return true;
}

} // namespace runtime_detail

namespace runtime_detail
{

[[nodiscard]] bool AppendOwnedDirectorZoneInPackets(
    MapRuntimeResult&          result,
    const MapSession&          session,
    const ZoneRegistry&        zoneRegistry,
    const MapContentAreaState* activeContentArea)
{
    const std::uint32_t sessionZoneId = ActiveCharacterZoneId(session);

    for (const MapDirectorState& director : session.directors)
    {
        if (!CanProjectDirector(director))
        {
            continue;
        }

        if (activeContentArea != nullptr &&
            director.actorId != activeContentArea->directorActorId &&
            director.actorId != activeContentArea->guildleveDirectorActorId)
        {
            continue;
        }

        if (director.zoneId != 0 && sessionZoneId != 0 && director.zoneId != sessionZoneId)
        {
            continue;
        }

        if (!AppendDirectorProjectionPackets(
                result,
                session,
                director,
                zoneRegistry,
                result.zoneInClientSends) ||
            !AppendGuildleveDirectorSync(director, result.zoneInClientSends))
        {
            return false;
        }
    }

    return true;
}

} // namespace runtime_detail

namespace runtime_detail
{

// playerWork.isRemainBonusPoint: the class budget exceeds the six spent values.
[[nodiscard]] bool HasUnspentBonusPoints(const MapSession& session)
{
    if (!session.character.has_value())
    {
        return false;
    }
    const CharacterAttributeAllocation& allocation = session.character->attributeAllocation;
    const std::uint64_t                 spent =
        static_cast<std::uint64_t>(allocation.strength) + allocation.vitality + allocation.dexterity +
        allocation.intelligence + allocation.mind + allocation.piety;
    return spent < static_cast<std::uint64_t>(session.bonusPointBudget);
}

// KickEvent writes the resolved owner actor at payload 0x04.
inline constexpr std::size_t kKickEventOwnerActorOffset = 0x04;

[[nodiscard]] std::optional<std::uint32_t> KickEventOwner(const protocol::SubPacket& packet)
{
    const std::optional<std::uint16_t> opcode = packet.GameOpcode();
    if (!opcode.has_value() ||
        *opcode != static_cast<std::uint16_t>(protocol::MapServerOpcode::KickEvent) ||
        packet.payload.size() < kKickEventOwnerActorOffset + sizeof(std::uint32_t))
    {
        return std::nullopt;
    }

    std::uint32_t owner = 0;
    std::memcpy(&owner, packet.payload.data() + kKickEventOwnerActorOffset, sizeof(owner));
    return owner;
}

[[nodiscard]] bool KicksEventOnActor(
    std::span<const protocol::SubPacket> packets,
    std::uint32_t                        actorId)
{
    return std::any_of(
        packets.begin(),
        packets.end(),
        [actorId](const protocol::SubPacket& packet)
        {
            return KickEventOwner(packet) == actorId;
        });
}

[[nodiscard]] bool BatchKicksEventOnActor(
    const MapRuntimeResult& result,
    std::uint32_t           actorId)
{
    return KicksEventOnActor(result.clientSends, actorId) ||
           KicksEventOnActor(result.zoneInClientSends, actorId);
}

} // namespace runtime_detail

using runtime_detail::AppendOwnedDirectorZoneInPackets;
using runtime_detail::ApplyZoneInStateForSave;
using runtime_detail::BatchKicksEventOnActor;
using runtime_detail::EquippedOffhandToolKind;
using runtime_detail::HasUnspentBonusPoints;
using runtime_detail::IsFishingEnabled;
using runtime_detail::kGuildleveTrackerRefreshDelayMs;
using runtime_detail::kReturnReviveDelayMs;
using runtime_detail::ResetSessionPresentation;

bool MapRuntime::ApplyZoneInCompleteReestablish(
    MapRuntimeResult&              result,
    const MapPacketProcessorEvent& event)
{
    if (event.action != MapSessionAction::ZoneInComplete)
    {
        return true;
    }

    MapSession* session = sessions_.GetSession(event.sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    // The client answered this bundle, so the stall watch has nothing to report.
    session->pendingZoneIn.reset();
    session->zoneInCompleteAtMillis = SeamlessPeerRetentionNowMillis();

    // The get-up waits 1.5 s after the client has loaded [DESIGN].
    if (session->returnRevivePending && session->returnReviveAtMs == 0U)
    {
        session->returnReviveAtMs = CurrentMillisecondsUtc() + kReturnReviveDelayMs;
    }

    // The client tries to open the tracker once while it is still loading.
    if (std::any_of(session->directors.begin(), session->directors.end(), [](const MapDirectorState& director)
                    {
                        return director.guildleve && director.guildleve->phase == MapDirectorState::Guildleve::Phase::Started;
                    }))
    {
        session->guildleveTrackerRefreshAtMs = CurrentMillisecondsUtc() + kGuildleveTrackerRefreshDelayMs;
    }

    // Release the content update gate after the client finishes loading.
    for (MapContentAreaState& contentArea : session->contentAreas)
    {
        if (!contentArea.isFinished)
        {
            contentArea.warpComplete = true;
        }
    }

    if (!SyncPlayerVisibility(*session))
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    // The client is now loaded, so a bonus deferred while zoning is reconciled
    // for the party, whose earlier arrivals could not count this member yet.
    ReconcilePartyBonus(*session, true);

    // A zone change or login moves what fits out of the loot list and discards the rest.
    lootListClearPending_.insert(session->ActorId());
    if (ClearLootList(session->ActorId()))
    {
        lootListClearPending_.erase(session->ActorId());
    }
    session = sessions_.GetSession(event.sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    // A relog restores a saved Skirmish lockout. Only this scalar shows it to the client.
    PublishSkirmishTimer(*session, CurrentSecondsUtc());
    PublishContentTimers(*session, CurrentSecondsUtc());
    // This resend keeps a saved Behest timer in the Status window after a relog.
    const std::uint64_t behestNow = behestClock_ ? behestClock_() : CurrentSecondsUtc();
    if (session->character && (session->character->timers.GetValue(CharacterTimerSlot::Behests) > behestNow ||
                               session->character->timers.GetValue(CharacterTimerSlot::CompanyBehests) > behestNow))
    {
        PublishBehestTimers(*session, behestNow);
    }
    // This resend restores the Return recast after a relog or map handoff.
    PublishReturnRecast(*session, CurrentSecondsUtc());

    const auto latched = zoneInCompleteReestablishedArrivalCount_.find(event.sessionId);
    if (latched != zoneInCompleteReestablishedArrivalCount_.end() && latched->second == session->zoneInArrivalCount)
    {
        return true;
    }

    // The re-establish below is the only path that arms a private-area spawn row's quest ENpc
    // state, so a row placed inside a content area would ship without it.
    if (session->currentContentGroupId != 0)
    {
        return true;
    }

    const std::size_t arrivalCount = session->zoneInArrivalCount;
    if (!ApplyLuaHook(result, MapLuaHookKind::OnZoneIn, event.sessionId, event.zoneId))
    {
        return false;
    }
    // A script may have moved the player on; the next arrival dispatches its own hook, and
    // a spawn needs a ready player.
    const MapSession* afterZoneIn = sessions_.GetSession(event.sessionId);
    if (afterZoneIn != nullptr && afterZoneIn->zoneInArrivalCount == arrivalCount && afterZoneIn->zoneInComplete &&
        !afterZoneIn->pendingZoneIn.has_value() && !afterZoneIn->needsZoneIn && !afterZoneIn->updatesLocked &&
        !ApplyLuaHook(result, MapLuaHookKind::OnZoneInComplete, event.sessionId, event.zoneId))
    {
        return false;
    }
    session = sessions_.GetSession(event.sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    if (luaRuntime_ != nullptr)
    {
        static_cast<void>(luaRuntime_->RefreshQuestEnpcs(*session));
        MergePendingClientSends(result, *session);
        if (!DispatchActorSpawnHooks(result, *session, session->streamedActorIds))
        {
            return false;
        }
    }

    zoneInCompleteReestablishedArrivalCount_[event.sessionId] = session->zoneInArrivalCount;
    partyLootPublished_.erase(session->ActorId());
    if (HasPartyLootView(session->ActorId()))
    {
        PublishPartyLoot(session->ActorId(), true);
    }
    return true;
}

void MapRuntime::PublishReturnRecast(MapSession& session, const std::uint64_t nowSeconds)
{
    if (!session.character)
    {
        return;
    }
    const std::uint64_t endpoint = session.character->timers.GetValue(CharacterTimerSlot::ReturnTimer);
    if (endpoint <= nowSeconds)
    {
        return;
    }
    if (auto recast = protocol::map::BuildSetControlStatePacket(session.ActorId(), protocol::map::kSetControlStateSubOpReturnRecast, static_cast<std::uint32_t>(endpoint - nowSeconds), static_cast<std::uint32_t>(nowSeconds)))
    {
        AppendPendingSessionSends(session.sessionId, { *recast });
    }
}

bool MapRuntime::ApplyZoneInIntent(
    MapRuntimeResult& result,
    std::uint32_t     sessionId,
    MapRuntimeIntent  intent,
    bool              suppressCurrentContentGroupProjection)
{
    if (intent != MapRuntimeIntent::DoLoginZoneIn && intent != MapRuntimeIntent::DoTransferZoneIn && intent != MapRuntimeIntent::DoContentTransferZoneIn)
    {
        return true;
    }

    ReconcileAllSaintsWake();

    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        ShowWarningFmt("zone-in rejected: missing session: sessionId={}", sessionId);
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    if (intent != MapRuntimeIntent::DoLoginZoneIn && !Inventory().CloseLocalGuildleveSynthesisForTransfer(*session, "local-synthesis-zone-in"))
    {
        result.error                    = MapRuntimeError::CharacterSaveFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return false;
    }

    ZoneInPlan plan;
    if (intent == MapRuntimeIntent::DoLoginZoneIn)
    {
        Movement().NormalizeLoginSeamZone(*session);
        plan = PlanLoginZoneIn(*session, zoneRegistry_);
    }
    else if (intent == MapRuntimeIntent::DoContentTransferZoneIn)
    {
        plan = PlanContentTransferZoneIn(*session, zoneRegistry_);
    }
    else
    {
        plan = PlanTransferZoneIn(*session, zoneRegistry_);
    }

    if (!plan.Succeeded())
    {
        ShowWarningFmt(
            "zone-in rejected: plan failed: planError={} sessionId={} zoneId={}",
            static_cast<int>(plan.error),
            sessionId,
            plan.zoneId);
        result.zoneInError = plan.error;
        result.zoneInPlans.push_back(std::move(plan));
        result.error = MapRuntimeError::ZoneInFailed;
        return false;
    }

    if (plan.kind != ZoneInKind::Login)
    {
        Inventory().CancelSeparatedTrade(result, *session);
    }

    if (plan.droppedLoginDirectorActorId != 0 &&
        BatchKicksEventOnActor(result, plan.droppedLoginDirectorActorId))
    {
        // A login director left behind by an earlier zone is normal; a kick on
        // one this arrival drops names an actor the client never receives, so the
        // director has to be created in the destination zone.
        ShowWarningFmt(
            "zone-in dropped a kicked login director from another zone: sessionId={} directorActorId={:#010x} directorZoneId={} destinationZoneId={}",
            sessionId,
            plan.droppedLoginDirectorActorId,
            plan.droppedLoginDirectorZoneId,
            plan.zoneId);
    }

    if (plan.kind != ZoneInKind::Login)
    {
        // A transfer replaces every client actor, so the retainer needs no
        // despawn, but its event and waits must not outlive it.
        EventRuntimeResult despawned = DespawnSummonedRetainer(*session, false);
        for (protocol::SubPacket& packet : despawned.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }

        // The arrival drops the client's logout widget, so a parked logout can get no answer.
        if (session->eventCoroutineWait.has_value() && session->eventCoroutineWait->eventOwner == kLogoutCommandOwner)
        {
            if (session->currentEventOwner == kLogoutCommandOwner)
            {
                EventRuntimeResult ended = EndCurrentEvent(sessionId);
                result.clientSends.insert(
                    result.clientSends.end(),
                    std::make_move_iterator(ended.clientSends.begin()),
                    std::make_move_iterator(ended.clientSends.end()));
            }
            ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Foreground, "logout-zone-change");
        }
    }
    PlayerRegistryResult playerResult = players_.AddOrMovePlayer(*session, plan);
    if (!playerResult.Succeeded())
    {
        ShowWarningFmt(
            "zone-in rejected: player registry failed: registryError={} sessionId={} zoneId={}",
            static_cast<int>(playerResult.error),
            sessionId,
            plan.zoneId);
        result.playerRegistryError = playerResult.error;
        result.zoneInPlans.push_back(std::move(plan));
        result.error = MapRuntimeError::PlayerRegistryFailed;
        return false;
    }

    ZoneInDispatchPlan dispatchPlan = BuildZoneInDispatchPlan(plan);
    if (!dispatchPlan.Succeeded())
    {
        ShowWarningFmt(
            "zone-in rejected: dispatch plan failed: dispatchError={} sessionId={} zoneId={}",
            static_cast<int>(dispatchPlan.error),
            sessionId,
            plan.zoneId);
        result.zoneInDispatchError = dispatchPlan.error;
        result.zoneInPlans.push_back(std::move(plan));
        result.error = MapRuntimeError::ZoneInDispatchFailed;
        return false;
    }

    const CharacterCore* character = session->character.has_value()
                                         ? &*session->character
                                         : nullptr;

    std::vector<EffectId>        lostOnZone;
    std::optional<CharacterCore> projectedCharacter;
    const CharacterCore*         dispatchCharacter = character;
    if (intent != MapRuntimeIntent::DoLoginZoneIn && character != nullptr)
    {
        StatusEffectContainer projectedEffects = session->statusEffects;
        lostOnZone                             = projectedEffects.RemoveFlagged(status_effect_flag::kLostOnZone);
        // Player effects carry no native flags, so the catalog flag decides.
        for (const StatusEffect& effect : session->statusEffects.Effects())
        {
            if ((statusEffectCatalog_.FindFlags(kCharacterStatusEffectIdBase + ToRawEffectId(effect.id)) & catalog_flag::kLoseOnZoning) != 0U &&
                std::find(lostOnZone.begin(), lostOnZone.end(), effect.id) == lostOnZone.end())
            {
                lostOnZone.push_back(effect.id);
            }
        }
        if (!lostOnZone.empty())
        {
            projectedCharacter = *character;
            std::vector<CharacterStatusEffect>& projectedRows =
                projectedCharacter->statusEffects;
            projectedRows.erase(
                std::remove_if(
                    projectedRows.begin(),
                    projectedRows.end(),
                    [&lostOnZone](const CharacterStatusEffect& row)
                    {
                        return std::any_of(
                            lostOnZone.begin(),
                            lostOnZone.end(),
                            [&row](EffectId lost)
                            {
                                return row.statusId ==
                                       kCharacterStatusEffectIdBase + ToRawEffectId(lost);
                            });
                    }),
                projectedRows.end());
            dispatchCharacter = &*projectedCharacter;
        }
    }

    std::optional<AchievementSummary> achievementSummary;
    if (achievementLookupEnabled_ && character != nullptr)
    {
        AchievementSummaryResult achievementResult = GetAchievementSummary(character->id);
        if (!achievementResult.Succeeded())
        {
            ShowWarningFmt(
                "zone-in rejected: achievement summary failed: repositoryError={} sessionId={} zoneId={}",
                static_cast<int>(achievementResult.error),
                sessionId,
                plan.zoneId);
            result.achievementRepositoryError = achievementResult.error;
            result.error                      = MapRuntimeError::AchievementSummaryLoadFailed;
            result.zoneInPlans.push_back(std::move(plan));
            return false;
        }

        achievementSummary = std::move(*achievementResult.summary);
    }

    PlayerInitSessionFacts initFacts;
    initFacts.hasUnspentBonusPoints = HasUnspentBonusPoints(*session);
    initFacts.statusEffects         = &session->statusEffects;
    const ZoneDefinition* initZone  = zoneRegistry_.GetZone(plan.zoneId);
    initFacts.lowBazaarTax          = initZone != nullptr && (initZone->isInn || initZone->isWard);
    if (character != nullptr)
    {
        initFacts.learnedCommandIds = LearnedCommandIds(*character);
        initFacts.additionalActions = PrepareAdditionalActionLayout(*character, commandAcquisition_);
        initFacts.offhandToolKind   = EquippedOffhandToolKind(*character, luaRuntime_);
        initFacts.fishingEnabled    = IsFishingEnabled(*character, luaRuntime_);
        initFacts.sheetAttack       = SheetAttackRating(*session);
        initFacts.sheetDefense      = SheetDefenseRating(*session);
    }

    ZoneInDispatchPacketPlan packetPlan =
        BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry_,
            dispatchCharacter,
            achievementSummary.has_value() ? &*achievementSummary : nullptr,
            CurrentSecondsUtc(),
            zonePrivateAreaRegistry_,
            initFacts);
    if (!packetPlan.Succeeded())
    {
        ShowWarningFmt(
            "zone-in rejected: packet plan failed: packetError={} sessionId={} zoneId={}",
            static_cast<int>(packetPlan.error),
            sessionId,
            plan.zoneId);
        result.zoneInDispatchError = packetPlan.error;
        result.zoneInPlans.push_back(std::move(plan));
        result.error = MapRuntimeError::ZoneInDispatchFailed;
        return false;
    }

    ResetSessionPresentation(*session, plan.zoneId);
    if (!ApplyZoneInWeatherOverride(packetPlan, plan.zoneId, *session))
    {
        ShowWarningFmt(
            "zone-in rejected: weather override failed: sessionId={} zoneId={}",
            sessionId,
            plan.zoneId);
        result.error = MapRuntimeError::PacketBuildFailed;
        result.zoneInPlans.push_back(std::move(plan));
        return false;
    }

    result.zoneInDispatchIntents.insert(
        result.zoneInDispatchIntents.end(),
        dispatchPlan.intents.begin(),
        dispatchPlan.intents.end());
    result.zoneInRuntimeActions.insert(
        result.zoneInRuntimeActions.end(),
        packetPlan.runtimeActions.begin(),
        packetPlan.runtimeActions.end());
    const std::size_t zoneInClientSendInsertIndex = result.clientSends.size();
    const std::size_t zoneInClientSendOffset      = result.zoneInClientSends.size();
    result.zoneInClientSends.insert(
        result.zoneInClientSends.end(),
        std::make_move_iterator(packetPlan.clientSends.begin()),
        std::make_move_iterator(packetPlan.clientSends.end()));
    result.deferredZoneInDispatchIntents.insert(
        result.deferredZoneInDispatchIntents.end(),
        std::make_move_iterator(packetPlan.deferredIntents.begin()),
        std::make_move_iterator(packetPlan.deferredIntents.end()));

    if (session->character.has_value())
    {
        RemovePlayerFromAllKnowers(session->character->id);
    }
    Inventory().ReconcileGatheringNodeCompletions(*session, false);
    for (auto id : sessions_.SessionIds())
    {
        if (auto* owner = sessions_.GetSession(id))
        {
            for (auto& area : owner->contentAreas)
            {
                std::erase_if(area.guildleveGatherReservations, [session](const auto& reservation)
                              {
                                  return reservation.second == session->ActorId();
                              });
            }
        }
    }
    session->streamedActorIds.clear();
    session->streamedTruthGatheringActorIds.clear();
    session->truthGatheringNodes.ClearReveal();
    session->pendingTruthRevealOutput = false;
    session->pendingLandGatheringSource.reset();
    session->pendingFishingSource.reset();
    session->activeLandGatheringSession.reset();
    session->activeLandGatheringStartPosition.reset();
    session->activeFishingSession.reset();
    session->activeFishingPoolId  = 0;
    session->activeFishingPointId = 0;
    session->activeFishingAreaId  = 0;
    session->activeFishingZoneId  = 0;
    session->activeFishingMode    = fishing::FishingMode::Rod;
    session->activeFishingDepth   = 5;
    session->activeFishingBait.reset();
    session->knownPlayerActorIds.clear();
    // The client's fresh actor starts with no sign.
    session->targetSign = 0;
    // Visibility waits for the client to confirm this arrival. The flag flips
    // back on the next ZoneInComplete packet.
    session->zoneInComplete         = false;
    session->zoneInCompleteAtMillis = 0U;
    session->observedClassLevel.reset();
    // Cleared before the hooks run, so a request an onZoneIn hook sends keeps its origin.
    session->pendingZoneTransferOrigin.reset();

    // Recorded before the runtime actions run: a zone Lua onZoneIn hook can
    // re-enter this function, and the innermost dispatch is the arrival the
    // client is actually being sent to.
    MapZoneInPendingState pending;
    pending.zoneId          = plan.zoneId;
    pending.privateAreaType = plan.privateAreaType;
    pending.spawnType       = plan.spawnType;
    pending.privateArea     = plan.privateArea;
    session->pendingZoneIn  = std::move(pending);

    const auto zoneInRegistrationGeneration = session->registrationGeneration;
    bool       replanRequested              = false;
    // Output and counters before the plan's own actions; a replan keeps only these.
    const auto clientSendsBeforePlan        = result.clientSends.size();
    const auto scopedBackendSendsBeforePlan = result.scopedBackendSends.size();
    const auto backendSendsBeforePlan       = result.backendSends.size();
    const auto instanceUpdateCountBefore    = session->instanceUpdateCount;
    const auto lastInstanceUpdateForcedPre  = session->lastInstanceUpdateForced;
    if (!ApplyZoneInRuntimeActions(
            result,
            packetPlan.runtimeActions,
            suppressCurrentContentGroupProjection,
            zoneInClientSendOffset,
            replanRequested))
    {
        if (replanRequested)
        {
            // The airship landing moved after arrival. The saved placement is applied and
            // the travel state is gone, so a second pass plans from it and cannot re-accept.
            auto* current = sessions_.GetSession(sessionId);
            if (current == nullptr || current->registrationGeneration != zoneInRegistrationGeneration)
            {
                result.error = MapRuntimeError::MissingSession;
                return false;
            }
            current->pendingZoneIn.reset();
            // Drop only this plan's output. Earlier output, such as a staged trade cancel, stays.
            result.clientSends.resize(clientSendsBeforePlan);
            result.backendSends.resize(backendSendsBeforePlan);
            result.scopedBackendSends.resize(scopedBackendSendsBeforePlan);
            result.zoneInClientSends.resize(zoneInClientSendOffset);
            current->instanceUpdateCount      = instanceUpdateCountBefore;
            current->lastInstanceUpdateForced = lastInstanceUpdateForcedPre;
            const std::uint32_t appliedZoneId = current->character.has_value() ? current->character->EffectiveZoneId() : 0;
            if (appliedZoneId != 0 && zoneRegistry_.GetZone(appliedZoneId) == nullptr)
            {
                // The booking is durably Arrived and the row holds the applied placement,
                // so the next login places the character there; this dispatch only fails.
                ShowErrorFmt(
                    "zone-in failed: applied airship landing zone is not served by this map: sessionId={} appliedZoneId={}",
                    sessionId,
                    appliedZoneId);
                result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
                result.error                    = MapRuntimeError::CharacterSaveFailed;
                return false;
            }
            return ApplyZoneInIntent(result, sessionId, intent, suppressCurrentContentGroupProjection);
        }
        ShowWarningFmt(
            "zone-in rejected: runtime actions failed: error={} sessionId={} zoneId={}",
            static_cast<int>(result.error),
            sessionId,
            plan.zoneId);
        // A rejected arrival is not a client that failed to answer.
        if (auto* current = sessions_.GetSession(sessionId); current && current->registrationGeneration == zoneInRegistrationGeneration)
        {
            current->pendingZoneIn.reset();
        }
        result.zoneInPlans.push_back(std::move(plan));
        return false;
    }

    const std::size_t zoneInClientSendCount =
        result.zoneInClientSends.size() - zoneInClientSendOffset;
    if (zoneInClientSendCount != 0)
    {
        ZoneInClientSendSegment segment;
        segment.clientSendInsertIndex  = zoneInClientSendInsertIndex;
        segment.zoneInClientSendOffset = zoneInClientSendOffset;
        segment.zoneInClientSendCount  = zoneInClientSendCount;
        result.zoneInClientSendSegments.push_back(segment);
    }

    ZoneInApplyResult applyResult = ApplyZoneInPlan(*session, plan);
    if (!applyResult.Succeeded())
    {
        ShowWarningFmt(
            "zone-in rejected: apply failed: applyError={} sessionId={} zoneId={}",
            static_cast<int>(applyResult.error),
            sessionId,
            plan.zoneId);
        session->pendingZoneIn.reset();
        result.zoneInApplyError = applyResult.error;
        result.zoneInPlans.push_back(std::move(plan));
        result.error = MapRuntimeError::ZoneInApplyFailed;
        return false;
    }

    session->seamlessHasLastSample = false;
    // The leader's trusts follow into the new area and stay hidden until the gate reopens.
    CarryTrusts(*session);
    ClearNativeCombo(*this, *session, result.clientSends);
    // After the zone-in hooks, so a hook's same-zone move cannot outlive the landing.
    session->pendingReposition.reset();

    if (!lostOnZone.empty() && session->character.has_value())
    {
        for (EffectId lost : lostOnZone)
        {
            // Same teardown as expiry: the hook reverts the modifiers before the
            // status disappears.
            if (const StatusEffect* live = session->statusEffects.Get(lost); live != nullptr)
            {
                const StatusEffect departing = *live;
                FireStatusModifierHook(*session, departing, "onLose", result.clientSends);
            }
            static_cast<void>(session->statusEffects.Remove(lost));
        }

        std::vector<CharacterStatusEffect>& rows = session->character->statusEffects;
        rows.erase(
            std::remove_if(
                rows.begin(),
                rows.end(),
                [&lostOnZone](const CharacterStatusEffect& row)
                {
                    return std::any_of(
                        lostOnZone.begin(),
                        lostOnZone.end(),
                        [&row](EffectId lost)
                        {
                            return row.statusId ==
                                   kCharacterStatusEffectIdBase + ToRawEffectId(lost);
                        });
                }),
            rows.end());
    }

    result.zoneInPlans.push_back(std::move(plan));
    return true;
}

bool MapRuntime::ApplyZoneInRuntimeActions(
    MapRuntimeResult&                            result,
    std::span<const ZoneInDispatchRuntimeAction> actions,
    bool                                         suppressCurrentContentGroupProjection,
    std::size_t                                  zoneInClientSendBaseOffset,
    bool&                                        replanRequested)
{
    for (const ZoneInDispatchRuntimeAction& action : actions)
    {
        MapSession* session = sessions_.GetSession(action.sessionId);
        if (session == nullptr)
        {
            result.error = MapRuntimeError::MissingSession;
            return false;
        }

        switch (action.kind)
        {
            case ZoneInDispatchRuntimeActionKind::SendInstanceUpdate:
            {
                // Forced projection must immediately precede KickEvent.
                if (!action.force)
                {
                    if (suppressCurrentContentGroupProjection)
                    {
                        suppressCurrentContentGroupProjection = false;
                    }
                    else
                    {
                        EventRuntimeResult groupResult =
                            Social().SendCurrentContentGroup(action.sessionId, action.zoneId);
                        if (!groupResult.Succeeded())
                        {
                            if (groupResult.error == EventRuntimeError::MissingSession)
                            {
                                result.error = MapRuntimeError::MissingSession;
                            }
                            else if (groupResult.error == EventRuntimeError::MissingCharacter)
                            {
                                result.error = MapRuntimeError::MissingCharacter;
                            }
                            else
                            {
                                result.error = MapRuntimeError::PacketBuildFailed;
                            }

                            return false;
                        }

                        result.zoneInClientSends.insert(
                            result.zoneInClientSends.end(),
                            std::make_move_iterator(groupResult.clientSends.begin()),
                            std::make_move_iterator(groupResult.clientSends.end()));
                    }

                    if (FindActiveStarterContentArea(*session, action.zoneId) == nullptr)
                    {
                        EventRuntimeResult partyResult =
                            Social().SendCurrentParty(action.sessionId, action.zoneId);
                        if (!partyResult.Succeeded())
                        {
                            if (partyResult.error == EventRuntimeError::MissingSession)
                            {
                                result.error = MapRuntimeError::MissingSession;
                            }
                            else if (partyResult.error == EventRuntimeError::MissingCharacter)
                            {
                                result.error = MapRuntimeError::MissingCharacter;
                            }
                            else
                            {
                                result.error = MapRuntimeError::PacketBuildFailed;
                            }

                            return false;
                        }

                        result.zoneInClientSends.insert(
                            result.zoneInClientSends.end(),
                            std::make_move_iterator(partyResult.clientSends.begin()),
                            std::make_move_iterator(partyResult.clientSends.end()));
                    }
                }
                else
                {
                    if (!AppendForcedInstanceActorSpawn(result, *session, action))
                    {
                        return false;
                    }

                    if (!AppendAmbientMobSpawn(result, *session, action))
                    {
                        return false;
                    }

                    if (!AppendCurrentContentAreaActorSpawn(result, *session, action))
                    {
                        return false;
                    }

                    if (FindActiveStarterContentArea(*session, action.zoneId) != nullptr)
                    {
                        EventRuntimeResult partyResult =
                            Social().SendCurrentParty(action.sessionId, action.zoneId);
                        if (!partyResult.Succeeded())
                        {
                            if (partyResult.error == EventRuntimeError::MissingSession)
                            {
                                result.error = MapRuntimeError::MissingSession;
                            }
                            else if (partyResult.error == EventRuntimeError::MissingCharacter)
                            {
                                result.error = MapRuntimeError::MissingCharacter;
                            }
                            else
                            {
                                result.error = MapRuntimeError::PacketBuildFailed;
                            }

                            return false;
                        }

                        result.zoneInClientSends.insert(
                            result.zoneInClientSends.end(),
                            std::make_move_iterator(partyResult.clientSends.begin()),
                            std::make_move_iterator(partyResult.clientSends.end()));
                    }

                    if (!AppendOwnedDirectorZoneInPackets(
                            result,
                            *session,
                            zoneRegistry_,
                            FindActiveStarterContentArea(*session, action.zoneId)))
                    {
                        return false;
                    }
                }

                ++session->instanceUpdateCount;
                session->lastInstanceUpdateForced = action.force;
                break;
            }
            case ZoneInDispatchRuntimeActionKind::SavePlayerPosition:
            {
                if (session->character.has_value() && Movement().AirshipTravelHeld(*session))
                {
                    const auto landing = Movement().AcceptAirshipLanding(action.sessionId, action.zoneId);
                    if (landing == MapRuntimeMovement::AirshipLandingResult::AcceptedReplanned)
                    {
                        // The arrival is saved and applied; the caller discards this
                        // plan's output and plans again from the applied placement.
                        replanRequested = true;
                        return false;
                    }
                    if (landing != MapRuntimeMovement::AirshipLandingResult::Accepted)
                    {
                        result.clientSends.clear();
                        result.zoneInClientSends.resize(zoneInClientSendBaseOffset);
                        result.zoneInClientSendSegments.clear();
                        result.scopedBackendSends.clear();
                        result.backendSends.clear();
                        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
                        result.error                    = MapRuntimeError::CharacterSaveFailed;
                        return false;
                    }
                    session = sessions_.GetSession(action.sessionId);
                    if (!session || !ApplyZoneInStateForSave(result, *session, action))
                    {
                        return false;
                    }
                    break;
                }
                if (!ApplyZoneInStateForSave(result, *session, action))
                {
                    return false;
                }

                const bool positionStaged =
                    Movement().StagePositionPersistence(*session);
                // A newer registration owns the pending slot; avoid replaying
                // an obsolete zone-in save over it.
                if (!positionStaged)
                {
                    break;
                }
                const CharacterCore& zoneInCharacter = *session->character;
                CharacterSaveResult  saveResult      = RunOwnedCharacterSave(
                    zoneInCharacter.id,
                    [&zoneInCharacter]
                    {
                        return SavePlayerPosition(zoneInCharacter);
                    });
                if (!saveResult.Succeeded())
                {
                    result.characterRepositoryError = saveResult.error;
                    result.error                    = MapRuntimeError::CharacterSaveFailed;
                    return false;
                }

                Movement().ClearPositionPersistence(
                    session->character->id,
                    session->registrationGeneration);

                break;
            }
            case ZoneInDispatchRuntimeActionKind::ClearInstance:
                ++session->instanceClearCount;
                break;
            case ZoneInDispatchRuntimeActionKind::UnlockUpdates:
                session->updatesLocked = false;
                ++session->updatesUnlockCount;
                ReconcilePartyBonus(*session, true);
                break;
            case ZoneInDispatchRuntimeActionKind::CallLuaOnZoneIn:
                ++session->zoneInArrivalCount;
                if (luaRuntime_ != nullptr)
                {
                    if (!ApplyLuaHook(
                            result,
                            MapLuaHookKind::OnZoneIn,
                            action.sessionId,
                            action.zoneId))
                    {
                        return false;
                    }
                }
                else
                {
                    ++session->zoneInLuaCallCount;
                    session->lastZoneInLuaZoneId = action.zoneId;
                }
                break;
            case ZoneInDispatchRuntimeActionKind::TransferKeepListMassDelete:
                if (!Movement().AppendTransferKeepListMassDelete(result, action, zoneInClientSendBaseOffset))
                {
                    return false;
                }
                break;
        }
    }

    return true;
}

} // namespace bahamut::map
