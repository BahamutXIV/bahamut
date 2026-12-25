#include "map_runtime.h"

#include "battle/battle_entity.h"
#include "db/database.h"
#include "inventory/item_package.h"
#include "log/log.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "map_settings.h"
#include "parameter_data.h"
#include "protocol/game/s2c/0x0131_end_event.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/0x0194_set_grand_company.h"
#include "protocol/game/s2c/0x0198_set_chocobo_name.h"
#include "protocol/game/s2c/0x0199_set_has_chocobo.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AirshipMissingSession;
using runtime_detail::AppendExpSkillPointUpdate;
using runtime_detail::BazaarSignFlags;

namespace runtime_detail
{

AirshipRepositoryResult AirshipMissingSession()
{
    AirshipRepositoryResult result;
    result.resultCode = AirshipSaveResult::NotSaved;
    result.error      = AirshipBookingError::MissingCharacter;
    return result;
}

} // namespace runtime_detail

static std::span<const CharacterItemTradeQuantity> TradeQuantitiesForOwner(
    const CharacterCore* owner,
    std::uint32_t        actorId,
    std::uint16_t        packageId)
{
    if (owner != nullptr && owner->id == actorId)
    {
        if (const auto* package = FindCharacterItemPackage(*owner, packageId))
        {
            return package->tradeQuantities;
        }
    }
    return {};
}

static bool BuildInventoryResync(
    std::uint32_t                     actorId,
    const CharacterCore&              current,
    const CharacterCore&              previous,
    std::vector<protocol::SubPacket>& sends,
    const CharacterCore*              tradeOwner)
{
    auto begin = protocol::map::BuildInventoryBeginChangePacket(actorId);
    auto end   = protocol::map::BuildInventoryEndChangePacket(actorId);
    if (!begin || !end)
    {
        return false;
    }
    sends.push_back(std::move(*begin));
    for (const auto& pack : current.itemPackages)
    {
        const auto tradeQuantities = TradeQuantitiesForOwner(tradeOwner, actorId, pack.packageId);
        auto       plan            = BuildFullItemPackagePlan(actorId, pack, tradeQuantities);
        if (!plan.Succeeded())
        {
            return false;
        }
        // A slot the package no longer fills must be cleared on the client, before the package end.
        std::vector<std::uint16_t> vacated;
        const auto*                before = FindCharacterItemPackage(previous, pack.packageId);
        // BuildFullItemPackagePlan above already refused a package with no capacity.
        const auto capacity = GetCharacterItemPackageCapacity(pack.packageId);
        for (std::size_t slot = pack.items.size(); before && slot < before->items.size() && slot < *capacity; ++slot)
        {
            vacated.push_back(static_cast<std::uint16_t>(slot));
        }
        for (std::size_t index = 0; index < plan.entries.size(); ++index)
        {
            if (index + 1 == plan.entries.size() && !AppendRemovalPackets(actorId, vacated, sends))
            {
                return false;
            }
            if (plan.entries[index].packet)
            {
                sends.push_back(std::move(*plan.entries[index].packet));
            }
        }
    }
    auto entries = current.activeEquipment.entries;
    for (const auto& old : previous.activeEquipment.entries)
    {
        if (std::none_of(entries.begin(), entries.end(), [&](const auto& entry)
                         {
                             return entry.equipSlot == old.equipSlot;
                         }))
        {
            CharacterEquipmentEntry removed;
            removed.equipSlot = old.equipSlot;
            entries.push_back(removed);
        }
    }
    const auto equipment = BuildEquipmentChangeUpdatePlan(actorId, entries);
    if (!equipment.Succeeded())
    {
        return false;
    }
    for (const auto& entry : equipment.entries)
    {
        if (entry.packet)
        {
            sends.push_back(*entry.packet);
        }
    }
    sends.push_back(std::move(*end));
    return true;
}

bool BuildInventoryResync(std::uint32_t actorId, const CharacterCore& current, const CharacterCore& previous, std::vector<protocol::SubPacket>& sends)
{
    return BuildInventoryResync(actorId, current, previous, sends, current.id == actorId ? &previous : nullptr);
}

void ApplyAirshipInventory(CharacterCore& live, const CharacterCore& saved, std::uint64_t reserved)
{
    auto packages = saved.itemPackages;
    for (auto& package : packages)
    {
        const auto tradeQuantities = TradeQuantitiesForOwner(&live, saved.id, package.packageId);
        package.tradeQuantities.assign(tradeQuantities.begin(), tradeQuantities.end());
        std::erase_if(package.tradeQuantities, [&package](const auto& quantity)
                      {
                          return quantity.slot >= package.items.size() || package.items[quantity.slot].serverItemId != quantity.serverItemId;
                      });
    }
    live.itemPackages                   = packages;
    live.activeEquipment                = saved.activeEquipment;
    live.nextGeneratedServerItemIdFloor = std::max({ live.nextGeneratedServerItemIdFloor,
                                                     saved.nextGeneratedServerItemIdFloor,
                                                     reserved });
}

namespace
{

// The starter marker is written only with starter inventory, so a fresh fenced
// read decides it whenever reload applies that inventory.
void applyStarterArcherArrowsMarker(CharacterCore& live, const CharacterCore& saved)
{
    std::erase_if(live.vars, [](const CharacterVar& var)
                  {
                      return var.name == runtime_detail::kStarterArcherArrowsVar;
                  });
    const auto marker = std::find_if(saved.vars.begin(), saved.vars.end(), [](const CharacterVar& var)
                                     {
                                         return var.name == runtime_detail::kStarterArcherArrowsVar;
                                     });
    if (marker != saved.vars.end())
    {
        live.vars.push_back(*marker);
    }
}

// Bound each invitation, scene and pre-transfer completion to two minutes.
// xivl-decomp:docs/event/airship-scene-sequence.md#waits-removal-and-connection-failures
constexpr std::int64_t kAirshipScenePhaseTimeoutMillis = 120000;
// A busy event may defer boarding for thirty seconds past departure.
constexpr std::int64_t kAirshipBoardingGraceMillis = 30000;
// The client arrival type of a server-initiated NPC warp.
constexpr std::uint8_t kAirshipBoardingSpawnType = 10;
// The flight scenes start from a client-order notice kick on the attendant, not from a talk kick.
constexpr std::string_view kAirshipSceneEventName = "airshipTravel";
constexpr std::uint8_t     kAirshipSceneEventType = kTransportSceneEventType;
// The client holds the kicked type-5 notice as a pending type-55 block until the server admits it.
// xivl-decomp:docs/event/end-order-event-receiver.md (EndEvent types 50..55 share the cleanup selector table)
constexpr std::uint8_t kAirshipPendingNoticeType = 55;
// The scene is delegated to the static DftSrt quest actor, which the client must hold before the kick.
constexpr std::string_view kAirshipSceneDirectorName = "DftSrt";
constexpr std::uint32_t    kShipPortActorClassId     = 5900011;
// The city dock ship ports begin stt0 at second 110 and end0 at second 140 of a 300 second cycle.
// xivl-decomp:docs/resource/ferry-door-schedulers.md, section "Scripted map-object selectors".
constexpr std::int64_t kAirshipDockCycleSeconds    = 300;
constexpr std::int64_t kAirshipDockArrivalSecond   = 110;
constexpr std::int64_t kAirshipDockDepartureSecond = 140;

// Counts dock animation phases since the epoch: 0 idle, 1 from arrival, 2 from departure.
std::int64_t AirshipDockPhase(const std::int64_t nowUtcMillis)
{
    const std::int64_t seconds = nowUtcMillis / 1000;
    const std::int64_t second  = seconds % kAirshipDockCycleSeconds;
    const std::int64_t step    = second >= kAirshipDockDepartureSecond ? 2 : (second >= kAirshipDockArrivalSecond ? 1 : 0);
    return (seconds / kAirshipDockCycleSeconds) * 3 + step;
}

bool sameTravelPosition(const CharacterPosition& a, const CharacterPosition& b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z && a.rotation == b.rotation;
}

bool sameTravelPlacement(const AirshipPlacement& a, const AirshipPlacement& b)
{
    return a.zoneId == b.zoneId && sameTravelPosition(a.position, b.position) && a.spawnType == b.spawnType &&
           a.privateArea == b.privateArea && a.privateAreaType == b.privateAreaType &&
           a.contentReturn.has_value() == b.contentReturn.has_value() &&
           (!a.contentReturn || (a.contentReturn->zoneId == b.contentReturn->zoneId && sameTravelPosition(a.contentReturn->position, b.contentReturn->position)));
}

bool sameTravelSource(const MapAirshipTravel::RefusalSource& a, const MapAirshipTravel::RefusalSource& b)
{
    return sameTravelPlacement(a.placement, b.placement) && a.destinationZoneId == b.destinationZoneId &&
           a.sessionZoneId == b.sessionZoneId && a.worldRegistrationGeneration == b.worldRegistrationGeneration;
}

MapAirshipTravel::RefusalSource travelSource(const MapSession& session)
{
    const auto& character = *session.character;
    return { { character.currentZoneId, character.position, character.destinationSpawnType, character.currentPrivateArea, character.currentPrivateAreaType, character.contentReturn },
             character.destinationZoneId,
             session.zoneId,
             session.worldRegistrationGeneration };
}

// Every booking write is conditioned on the version and bumps it, so these name one row state.
bool sameTravelBooking(const AirshipBooking& a, const AirshipBooking& b)
{
    return a.bookingId == b.bookingId && a.version == b.version && a.lastOperationId == b.lastOperationId;
}

bool sameTravelTransaction(const AirshipTransaction& a, const AirshipTransaction& b)
{
    return a.operationId == b.operationId && a.kind == b.kind && a.expectedBookingId == b.expectedBookingId &&
           a.expectedVersion == b.expectedVersion && a.expectedState == b.expectedState && a.expectedLastOperationId == b.expectedLastOperationId &&
           a.registrationGeneration == b.registrationGeneration && a.reservedItemIdFloor == b.reservedItemIdFloor &&
           a.immutableRequest.has_value() == b.immutableRequest.has_value() &&
           (!a.immutableRequest || sameTravelBooking(*a.immutableRequest, *b.immutableRequest));
}

void applySavedTravelPlacement(MapSession& session, const CharacterCore& saved)
{
    session.character->position               = saved.position;
    session.character->currentZoneId          = saved.currentZoneId;
    session.character->destinationZoneId      = saved.destinationZoneId;
    session.character->destinationSpawnType   = saved.destinationSpawnType;
    session.character->currentPrivateArea     = saved.currentPrivateArea;
    session.character->currentPrivateAreaType = saved.currentPrivateAreaType;
    session.character->contentReturn          = saved.contentReturn;
    session.zoneId                            = saved.EffectiveZoneId();
}

// A fenced read that finds the exact predecessor and no trace of this operation.
bool provenAirshipNotSaved(const AirshipRepositoryResult& read, const AirshipTransaction& transaction, const AirshipBooking& predecessor)
{
    return read.resultCode == AirshipSaveResult::NotSaved && read.error == AirshipBookingError::None && read.booking && read.character &&
           transaction.expectedLastOperationId.Valid() && read.booking->lastOperationId != transaction.operationId &&
           read.booking->bookingId == transaction.expectedBookingId && read.booking->version == transaction.expectedVersion &&
           read.booking->state == transaction.expectedState && read.booking->lastOperationId == transaction.expectedLastOperationId &&
           sameTravelBooking(*read.booking, predecessor);
}

// Keeps the hold, phase and fence so the next call retries under a fresh operation ID.
void clearNotSavedAirshipTransaction(MapSession& session, const AirshipTransaction& transaction)
{
    session.airshipTravel->transaction.reset();
    session.airshipTravel->transactionSource.reset();
    if (session.pendingAirshipTransaction && sameTravelTransaction(*session.pendingAirshipTransaction, transaction))
    {
        session.pendingAirshipTransaction.reset();
    }
}

} // namespace

MapSession* MapRuntimeMovement::AirshipTravelOwner(
    std::uint32_t                               sessionId,
    std::uint32_t                               characterId,
    std::uint64_t                               registrationGeneration,
    const bahamut::ipc::AirshipTransferContext& context)
{
    auto*      live  = runtime_.sessions_.GetSession(sessionId);
    const auto fence = airshipPositionFences_.find(characterId);
    if (!live || !live->character || live->registrationGeneration != registrationGeneration || !live->airshipTravel ||
        live->airshipTravel->context != context || fence == airshipPositionFences_.end() ||
        fence->second.registrationGeneration != registrationGeneration || fence->second.owner != context)
    {
        return nullptr;
    }
    return live;
}

bool MapRuntimeMovement::OwnsFreshAirshipReload(const MapSession& session) const
{
    return runtime_.admissionBarrierEnabled_ && session.freshAirshipReloadStatus &&
           *session.freshAirshipReloadStatus == session.admissionStatus &&
           session.admissionStatus.mapRegistrationGeneration == session.registrationGeneration &&
           session.admissionStatus.worldRegistrationGeneration == session.worldRegistrationGeneration &&
           session.isLogin && !session.incomingZoneRequestId.Valid() &&
           !bahamut::ipc::HasAirshipTransferContext(session.incomingZoneRequestContext) &&
           runtime_.AuthorizeAdmissionTraffic(session.sessionId, *session.freshAirshipReloadStatus);
}

MapRuntimeResult MapRuntimeMovement::RecoverFreshAirshipLogin(std::uint32_t id)
{
    MapRuntimeResult held;
    held.scope                    = CaptureMapSessionScope(runtime_.sessions_, id);
    held.error                    = MapRuntimeError::CharacterSaveFailed;
    held.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
    auto* session                 = runtime_.sessions_.GetSession(id);
    if (!session || !session->character || !OwnsFreshAirshipReload(*session))
    {
        return held;
    }
    const auto reloadStatus = *session->freshAirshipReloadStatus;
    const auto generation   = session->registrationGeneration;
    const auto exactOwner   = [&]() -> MapSession*
    {
        auto* live = runtime_.sessions_.GetSession(id);
        return live && live->character && live->registrationGeneration == generation &&
                       live->freshAirshipReloadStatus == reloadStatus && live->admissionStatus == reloadStatus
                   ? live
                   : nullptr;
    };
    const auto currentOwner = [&]() -> MapSession*
    {
        auto* live = exactOwner();
        return live && OwnsFreshAirshipReload(*live) ? live : nullptr;
    };
    if (!runtime_.AdmissionWriterOwned())
    {
        return held;
    }
    session = currentOwner();
    if (!session || !session->airshipBooking || session->character->jailOrigin ||
        session->character->currentContentInstanceId != 0 || session->character->contentReturn)
    {
        return held;
    }
    if (session->airshipPendingHeld && !session->airshipTravel)
    {
        session->airshipTravel.emplace();
        session->airshipTravel->transactionSource = travelSource(*session);
        AirshipTransaction transaction;
        transaction.operationId             = NewAirshipOperationId();
        transaction.kind                    = AirshipOperationKind::PrepareTransfer;
        transaction.expectedBookingId       = session->airshipBooking->bookingId;
        transaction.expectedVersion         = session->airshipBooking->version;
        transaction.expectedState           = AirshipFinancialState::TransferPending;
        transaction.expectedLastOperationId = session->airshipBooking->lastOperationId;
        transaction.registrationGeneration  = generation;
        session->airshipTravel->transaction = transaction;
    }
    if (session->airshipTravel && session->airshipTravel->transaction &&
        session->airshipTravel->transaction->kind == AirshipOperationKind::PrepareTransfer)
    {
        const auto before      = travelSource(*session);
        const auto booking     = *session->airshipBooking;
        auto       transaction = *session->airshipTravel->transaction;
        const auto claimOwner  = [&](bool requireGrant = true) -> MapSession*
        {
            auto*      live  = exactOwner();
            const auto fence = airshipPositionFences_.find(id);
            if (!live || (requireGrant && !OwnsFreshAirshipReload(*live)) || !live->airshipBooking || !sameTravelBooking(*live->airshipBooking, booking) ||
                !sameTravelSource(travelSource(*live), before) || !live->airshipTravel ||
                !live->airshipPendingHeld || live->airshipTravel->phase != MapAirshipTravelPhase::Held || live->airshipTravel->requestSent ||
                !live->airshipTravel->transactionSource || !sameTravelSource(*live->airshipTravel->transactionSource, before) ||
                !live->airshipTravel->transaction || live->airshipTravel->transaction->operationId != transaction.operationId ||
                live->airshipTravel->transaction->registrationGeneration != generation ||
                fence == airshipPositionFences_.end() || fence->second.registrationGeneration != generation ||
                fence->second.owner != live->airshipTravel->context ||
                (live->airshipTravel->transaction->immutableRequest && !PendingAirshipLanding(*live->airshipTravel->transaction->immutableRequest, live->airshipTravel->context)) ||
                transaction.expectedBookingId != booking.bookingId || transaction.expectedVersion != booking.version ||
                transaction.expectedState != booking.state || transaction.expectedLastOperationId != booking.lastOperationId)
            {
                return nullptr;
            }
            return live;
        };
        if (!claimOwner())
        {
            return held;
        }
        auto recovered = transaction.immutableRequest ? ReadAirshipOutcomeFenced(id, &transaction) : AirshipRepositoryResult{};
        session        = claimOwner();
        if (!session)
        {
            return held;
        }
        if (!transaction.immutableRequest || recovered.resultCode == AirshipSaveResult::NotSaved)
        {
            auto claimed = ClaimAirshipTransfer(id, transaction, transaction.immutableRequest ? transaction.immutableRequest->updatedUtcMillis : CurrentMillisecondsUtc(), [&](const AirshipTransaction& retained)
                                                {
                                                    auto* live = claimOwner(false);
                                                    if (!live || !retained.immutableRequest)
                                                    {
                                                        return false;
                                                    }
                                                    const auto&                                pending = *retained.immutableRequest;
                                                    const bahamut::ipc::AirshipTransferContext context{ id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1] };
                                                    live->airshipTravel->transaction = retained;
                                                    live->airshipTravel->context     = context;
                                                    InstallAirshipPositionFence(id, generation, context);
                                                    return OwnsFreshAirshipReload(*live);
                                                });
            session      = claimOwner(false);
            if (!session)
            {
                return held;
            }
            // Preserve the retained after state even when the save reply is lost.
            if (claimed.transaction.immutableRequest)
            {
                session->airshipTravel->transaction = claimed.transaction;
            }
            if (!OwnsFreshAirshipReload(*session))
            {
                return held;
            }
            transaction = *session->airshipTravel->transaction;
            if (!transaction.immutableRequest)
            {
                return held;
            }
            recovered = ReadAirshipOutcomeFenced(id, &transaction);
            session   = claimOwner();
        }
        if (!session || !recovered.Succeeded() || !recovered.booking || !recovered.character ||
            !sameTravelBooking(*recovered.booking, *transaction.immutableRequest) ||
            !PendingAirshipLanding(*recovered.booking, session->airshipTravel->context) || !runtime_.AdmissionWriterOwned())
        {
            return held;
        }
        session = claimOwner();
        if (!session)
        {
            return held;
        }
        session->airshipBooking = recovered.booking;
        session->airshipTravel->transaction.reset();
        session->airshipTravel->transactionSource.reset();
    }
    session = currentOwner();
    if (!session)
    {
        return held;
    }
    if (session->airshipPendingHeld)
    {
        if (!session->airshipTravel || session->airshipTravel->transaction)
        {
            return held;
        }
        const auto landing = PendingAirshipLanding(*session->airshipBooking, session->airshipTravel->context);
        if (!landing)
        {
            return held;
        }
        if (!runtime_.zoneRegistry_.GetZone(landing->zoneId))
        {
            session->airshipTravel->phase = MapAirshipTravelPhase::Requested;
            if (!session->airshipTravel->refusalSource)
            {
                session->airshipTravel->refusalSource = travelSource(*session);
            }
            const auto& position = landing->position;
            const auto  request  = CreateZoneChangeRequest(id, { landing->zoneId, landing->spawnType, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation) }, session->airshipTravel->context);
            if (!request.requestId.Valid())
            {
                return held;
            }
            MapRuntimeResult control;
            control.scope                           = held.scope;
            session->incomingZoneAdmissionSucceeded = true;
            AppendMapBackendSend(control, control.scope, bahamut::ipc::SessionBeginConfirm{ id, 0, {}, {}, reloadStatus, session->incomingSourceAdmissionStatus, true });
            AppendMapBackendSend(control, control.scope, request);
            return control;
        }
        session->airshipTravel->phase              = MapAirshipTravelPhase::Landing;
        session->airshipTravel->landing            = *landing;
        session->character->destinationZoneId      = landing->zoneId;
        session->character->destinationSpawnType   = landing->spawnType;
        session->character->position               = landing->position;
        session->character->currentPrivateArea     = landing->privateArea;
        session->character->currentPrivateAreaType = landing->privateAreaType;
        session->zoneId                            = landing->zoneId;
        if (AcceptAirshipLanding(id, landing->zoneId) == AirshipLandingResult::Refused)
        {
            return held;
        }
    }
    session = currentOwner();
    if (!session || (session->airshipBooking->state != AirshipFinancialState::Arrived &&
                     session->airshipBooking->state != AirshipFinancialState::RefundDue && session->airshipBooking->state != AirshipFinancialState::Refunded))
    {
        return held;
    }
    runtime_.RefreshBonusPointPolicy(*session);
    runtime_.RefreshLuaPlayersInWorld();
    session = currentOwner();
    if (!session)
    {
        return held;
    }
    MapSessionPlan plan;
    plan.scope  = held.scope;
    plan.action = MapSessionAction::SessionStarted;
    plan.zoneId = session->zoneId;
    auto result = runtime_.RunPacketResult(WrapSessionPlan(id, std::move(plan)), id);
    session     = currentOwner();
    if (result.error == MapRuntimeError::None && session && !session->airshipPendingHeld)
    {
        session->incomingZoneAdmissionSucceeded     = true;
        session->incomingZoneAdmissionReloadPending = false;
        PrependMapBackendSend(result, result.scope, bahamut::ipc::SessionBeginConfirm{ id, 0, {}, {}, reloadStatus, session->incomingSourceAdmissionStatus });
    }
    return result;
}

void MapRuntimeMovement::ReconcileAirshipTravelTransaction(std::uint32_t id)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto*                            session = runtime_.sessions_.GetSession(id);
    if (runtime_.outerGenericVars_ || !session || !session->character || !session->airshipBooking || !session->airshipTravel ||
        !session->airshipTravel->transaction || !session->airshipTravel->transactionSource)
    {
        return;
    }
    const auto travel            = *session->airshipTravel;
    const auto transaction       = *travel.transaction;
    const auto booking           = *session->airshipBooking;
    const auto generation        = session->registrationGeneration;
    const auto before            = travelSource(*session);
    const auto freshReloadStatus = session->freshAirshipReloadStatus;
    const auto admissionStatus   = session->admissionStatus;
    const bool preparing         = transaction.kind == AirshipOperationKind::PrepareTransfer && transaction.expectedState == AirshipFinancialState::Booked;
    const bool claiming          = transaction.kind == AirshipOperationKind::PrepareTransfer && transaction.expectedState == AirshipFinancialState::TransferPending &&
                                   session->freshAirshipReloadStatus.has_value();
    const bool terminal          = (transaction.kind == AirshipOperationKind::MarkArrived || transaction.kind == AirshipOperationKind::MarkRefundDue) &&
                                   transaction.expectedState == AirshipFinancialState::TransferPending;
    if ((!preparing && !claiming && !terminal) || (!transaction.immutableRequest && !claiming) || !transaction.operationId.Valid() ||
        transaction.registrationGeneration != generation || before.worldRegistrationGeneration == 0 ||
        before.worldRegistrationGeneration != travel.transactionSource->worldRegistrationGeneration ||
        booking.characterId != session->character->id || booking.bookingId != transaction.expectedBookingId ||
        booking.version != transaction.expectedVersion || booking.state != transaction.expectedState || booking.lastOperationId != transaction.expectedLastOperationId ||
        (claiming && !transaction.immutableRequest ? bahamut::ipc::HasAirshipTransferContext(travel.context) : !PendingAirshipLanding(preparing || claiming ? *transaction.immutableRequest : booking, travel.context)))
    {
        return;
    }
    const auto incomingId   = travel.phase == MapAirshipTravelPhase::Landing && session->incomingZoneRequestContext == travel.context
                                  ? session->incomingZoneRequestId
                                  : bahamut::ipc::ZoneRequestId{};
    const auto currentOwner = [&]() -> MapSession*
    {
        auto* live = AirshipTravelOwner(id, booking.characterId, generation, travel.context);
        if (!live || live->admissionStatus != admissionStatus || live->freshAirshipReloadStatus != freshReloadStatus ||
            (freshReloadStatus && live->admissionStatus != *freshReloadStatus) ||
            live->character->id != booking.characterId ||
            live->character->jailOrigin || live->character->currentContentInstanceId != 0 ||
            !sameTravelSource(travelSource(*live), before) || !live->airshipBooking || !sameTravelBooking(*live->airshipBooking, booking) ||
            live->airshipTravel->phase != travel.phase ||
            live->airshipTravel->requestSent != travel.requestSent || !sameTravelPlacement(live->airshipTravel->landing, travel.landing) ||
            !live->airshipTravel->transaction || !sameTravelTransaction(*live->airshipTravel->transaction, transaction) ||
            !live->airshipTravel->transactionSource || !sameTravelSource(*live->airshipTravel->transactionSource, *travel.transactionSource) ||
            HasQueuedZoneRequest(id, 0, incomingId) || runtime_.pendingParticipantReturns_.contains(id))
        {
            return nullptr;
        }
        return live;
    };
    if (!currentOwner())
    {
        return;
    }
    auto recovered = ReadAirshipOutcomeFenced(booking.characterId, &transaction);
    session        = currentOwner();
    if (!session || recovered.error != AirshipBookingError::None || !recovered.character || !recovered.booking ||
        (recovered.resultCode != AirshipSaveResult::Saved && recovered.resultCode != AirshipSaveResult::NotSaved))
    {
        return;
    }
    if ((runtime_.admissionBarrierEnabled_ && !runtime_.AuthorizeAdmissionTraffic(id, admissionStatus)) ||
        (session->freshAirshipReloadStatus && !OwnsFreshAirshipReload(*session)))
    {
        // Revocation forbids continuation, but exact readback can close the old expected result.
        session->airshipBooking = std::move(recovered.booking);
        session->airshipTravel->transaction.reset();
        session->airshipTravel->transactionSource.reset();
        session->airshipTravel->phase = MapAirshipTravelPhase::Held;
        return;
    }
    if (claiming)
    {
        if (recovered.Succeeded())
        {
            session->airshipBooking = std::move(recovered.booking);
            session->airshipTravel->transaction.reset();
            session->airshipTravel->transactionSource.reset();
            session->airshipTravel->phase = MapAirshipTravelPhase::Held;
        }
        return;
    }
    if (recovered.resultCode == AirshipSaveResult::NotSaved)
    {
        if (terminal)
        {
            if (provenAirshipNotSaved(recovered, transaction, booking))
            {
                clearNotSavedAirshipTransaction(*session, transaction);
            }
            return;
        }
        // A failed Prepare never owned placement. Preserve any subsequent live movement.
        if (!sameTravelBooking(*recovered.booking, booking))
        {
            return;
        }
    }
    else
    {
        if (!sameTravelSource(before, *travel.transactionSource))
        {
            return;
        }
        // Prepare saves the origin in the booking, not the character's live placement.
        if (terminal)
        {
            applySavedTravelPlacement(*session, *recovered.character);
        }
    }
    session->airshipBooking = std::move(recovered.booking);
    if (session->pendingAirshipTransaction && sameTravelTransaction(*session->pendingAirshipTransaction, transaction))
    {
        session->pendingAirshipTransaction.reset();
    }
    if (preparing && recovered.resultCode == AirshipSaveResult::Saved)
    {
        session->airshipTravel->transaction.reset();
        session->airshipTravel->transactionSource.reset();
        session->airshipTravel->phase = MapAirshipTravelPhase::Held;
        session->airshipPendingHeld   = true;
        return;
    }
    session->pendingZoneTransferOrigin.reset();
    session->airshipPendingHeld = false;
    session->airshipTravel.reset();
    dirtyPositionSlots_.erase(booking.characterId);
    positionPersistenceRegistrationGenerations_[booking.characterId] = generation;
    ReleaseAirshipPositionFence(booking.characterId, generation);
    runtime_.ContinuePeerLossAfterAirshipResolution(*session, travel.context);
    // Financial projection still builds its publication before applying inventory.
    if (session->airshipInventoryStatus == AirshipInventoryStatus::OutcomeUnknown)
    {
        session->airshipInventoryStatus = AirshipInventoryStatus::CacheResyncRequired;
    }
}

void MapRuntimeMovement::RejectAirshipTransfer(const bahamut::ipc::WorldError& message)
{
    auto* session = runtime_.sessions_.GetSession(message.sessionId);
    if (runtime_.outerGenericVars_ || message.errorCode != bahamut::ipc::kWorldErrorZoneChangeAirshipRejected ||
        !session || !session->character || !session->airshipBooking || !session->airshipTravel ||
        session->registrationGeneration != message.sessionGeneration || session->worldRegistrationGeneration == 0)
    {
        return;
    }
    // The normal paired-scene producer applies only ProcessWorldError's published-request proof.
    if (!session->airshipTravel->requestSent && session->airshipScene &&
        session->airshipScene->phase == AirshipSceneReceipt::Phase::Complete &&
        session->airshipScene->registrationGeneration == session->registrationGeneration &&
        session->airshipScene->worldRegistrationGeneration == session->worldRegistrationGeneration &&
        session->airshipScene->bookingId == session->airshipBooking->bookingId && session->pendingZoneRequestResult &&
        bahamut::ipc::ToBytes(*session->pendingZoneRequestResult) == bahamut::ipc::ToBytes(message) &&
        session->pendingZoneRequestId == message.requestId && session->airshipTravel->context == message.airshipTransfer)
    {
        session->airshipTravel->requestSent = true;
    }
    const auto              pending          = *session->airshipBooking;
    const auto              context          = message.airshipTransfer;
    const auto              generation       = session->registrationGeneration;
    constexpr std::uint64_t allRegistrations = 0;
    const auto              before           = session->airshipTravel->refusalSource.value_or(travelSource(*session));
    const auto              admissible       = [&](const AirshipBooking& booking)
    {
        if (booking.originStatus != AirshipOriginStatus::Captured || !booking.origin)
        {
            return false;
        }
        const auto& origin = *booking.origin;
        // Content reload needs its own current admission, never a saved instance name.
        return origin.zoneId == pending.originZoneId && runtime_.zoneRegistry_.GetZone(origin.zoneId) &&
               !origin.contentReturn && (!origin.privateArea ? origin.privateAreaType == 0 : !IsContentPrivateAreaName(*origin.privateArea) && runtime_.zonePrivateAreaRegistry_ && runtime_.zonePrivateAreaRegistry_->GetPrivateArea(origin.zoneId, *origin.privateArea, origin.privateAreaType));
    };
    const auto currentOwner = [&]() -> MapSession*
    {
        auto* live = AirshipTravelOwner(message.sessionId, pending.characterId, generation, context);
        if (!live || (live->freshAirshipReloadStatus && !OwnsFreshAirshipReload(*live)) ||
            live->worldRegistrationGeneration != before.worldRegistrationGeneration || live->zoneId != before.sessionZoneId ||
            live->airshipTravel->phase != MapAirshipTravelPhase::Requested || !live->airshipTravel->requestSent ||
            !live->airshipBooking ||
            !PendingAirshipLanding(*live->airshipBooking, context) || !SameAirshipQuote(live->airshipBooking->quote, pending.quote) ||
            HasQueuedZoneRequest(message.sessionId, allRegistrations) || runtime_.pendingParticipantReturns_.contains(message.sessionId))
        {
            return nullptr;
        }
        const auto& character = *live->character;
        if (character.id != pending.characterId || character.jailOrigin || character.currentContentInstanceId != 0 || character.contentReturn ||
            character.currentZoneId != before.placement.zoneId || character.destinationZoneId != before.destinationZoneId ||
            character.destinationSpawnType != before.placement.spawnType || character.currentPrivateArea != before.placement.privateArea ||
            character.currentPrivateAreaType != before.placement.privateAreaType || !sameTravelPosition(character.position, before.placement.position))
        {
            return nullptr;
        }
        return live;
    };
    session = currentOwner();
    if (!session || !admissible(pending))
    {
        return;
    }
    const auto holdChangedOwner = [&]
    {
        auto* live = runtime_.sessions_.GetSession(message.sessionId);
        if (live && live->registrationGeneration == generation && live->airshipTravel && live->airshipTravel->context == context)
        {
            // A later error cannot recapture changed live placement as the old transaction's baseline.
            live->airshipTravel->phase = MapAirshipTravelPhase::Held;
        }
    };
    if (!session->airshipTravel->transaction)
    {
        session->airshipTravel->refusalSource     = before;
        session->airshipTravel->transactionSource = before;
        AirshipTransaction transaction;
        transaction.operationId             = NewAirshipOperationId();
        transaction.kind                    = AirshipOperationKind::MarkRefundDue;
        transaction.expectedBookingId       = pending.bookingId;
        transaction.expectedVersion         = pending.version;
        transaction.expectedState           = pending.state;
        transaction.expectedLastOperationId = pending.lastOperationId;
        transaction.registrationGeneration  = generation;
        session->airshipTravel->transaction = transaction;
        auto aborted                        = AbortAirshipTransfer(pending.characterId, transaction, nullptr, CurrentMillisecondsUtc(), [&](const AirshipTransaction& attempted)
                                                                   {
                                                auto* live = currentOwner();
                                                if (!live || !attempted.immutableRequest || !admissible(*attempted.immutableRequest) ||
                                                    !live->airshipTravel->transaction || live->airshipTravel->transaction->operationId != transaction.operationId)
                                                {
                                                    return false;
                                                }
                                                live->airshipTravel->transaction = attempted;
                                                return true;
                                                                   });
        session                             = currentOwner();
        if (!session || !session->airshipTravel->transaction || session->airshipTravel->transaction->operationId != transaction.operationId)
        {
            holdChangedOwner();
            return;
        }
        session->airshipTravel->transaction = aborted.transaction;
    }
    const auto transaction = *session->airshipTravel->transaction;
    if (!session->airshipTravel->refusalSource || transaction.kind != AirshipOperationKind::MarkRefundDue || transaction.registrationGeneration != generation ||
        transaction.expectedBookingId != pending.bookingId || transaction.expectedVersion != pending.version ||
        transaction.expectedState != pending.state || transaction.expectedLastOperationId != pending.lastOperationId ||
        !transaction.immutableRequest || transaction.immutableRequest->state != AirshipFinancialState::RefundDue)
    {
        return;
    }
    auto recovered = ReadAirshipOutcomeFenced(pending.characterId, &transaction);
    session        = currentOwner();
    if (session && session->airshipTravel->transaction && session->airshipTravel->transaction->operationId == transaction.operationId &&
        provenAirshipNotSaved(recovered, transaction, pending))
    {
        clearNotSavedAirshipTransaction(*session, transaction);
        return;
    }
    if (!session || !recovered.Succeeded() || !recovered.character || !recovered.booking ||
        !session->airshipTravel->transaction || session->airshipTravel->transaction->operationId != transaction.operationId)
    {
        if (!session)
        {
            holdChangedOwner();
        }
        return;
    }
    applySavedTravelPlacement(*session, *recovered.character);
    session->airshipBooking = std::move(recovered.booking);
    session->pendingZoneTransferOrigin.reset();
    session->airshipPendingHeld = false;
    session->airshipTravel.reset();
    // Fenced source retries cannot regain authority when the fence is released.
    dirtyPositionSlots_.erase(pending.characterId);
    positionPersistenceRegistrationGenerations_[pending.characterId] = generation;
    ReleaseAirshipPositionFence(pending.characterId, generation);
    runtime_.ContinuePeerLossAfterAirshipResolution(*session, context);
}

MapRuntimeMovement::AirshipLandingResult MapRuntimeMovement::AcceptAirshipLanding(std::uint32_t id, std::uint32_t zoneId)
{
    auto* session = runtime_.sessions_.GetSession(id);
    if (runtime_.outerGenericVars_ || !session || !session->character || !session->airshipTravel || !session->airshipBooking ||
        session->airshipTravel->phase != MapAirshipTravelPhase::Landing)
    {
        return AirshipLandingResult::Refused;
    }
    const auto generation      = session->registrationGeneration;
    const auto worldGeneration = session->worldRegistrationGeneration;
    const auto context         = session->airshipTravel->context;
    const auto admissionStatus = session->admissionStatus;
    const auto pending         = *session->airshipBooking;
    const auto landing         = PendingAirshipLanding(pending, context);
    if (!landing || landing->zoneId != zoneId || !runtime_.zoneRegistry_.GetZone(zoneId))
    {
        return AirshipLandingResult::Refused;
    }
    const auto currentOwner = [&]() -> MapSession*
    {
        auto* live = AirshipTravelOwner(id, pending.characterId, generation, context);
        if (!live || (runtime_.admissionBarrierEnabled_ && (live->admissionStatus != admissionStatus || !runtime_.AuthorizeAdmissionTraffic(id, admissionStatus))) ||
            (live->freshAirshipReloadStatus && !OwnsFreshAirshipReload(*live)) ||
            live->worldRegistrationGeneration != worldGeneration || live->airshipTravel->phase != MapAirshipTravelPhase::Landing ||
            !live->airshipBooking || !PendingAirshipLanding(*live->airshipBooking, context) ||
            !SameAirshipQuote(live->airshipBooking->quote, pending.quote))
        {
            return nullptr;
        }
        const auto& admitted  = live->airshipTravel->landing;
        const auto& character = *live->character;
        // The public landing must still be the placement actually admitted, before hooks run.
        // A live local landing is accepted from inside its zone-in, before the session
        // applies the destination zone, so the in-flight arrival names the zone instead.
        const bool arrivingInZone = live->zoneId == zoneId || (live->pendingZoneIn && live->pendingZoneIn->zoneId == zoneId && live->pendingZoneIn->spawnType == landing->spawnType);
        if (character.id != pending.characterId || character.EffectiveZoneId() != zoneId || !arrivingInZone ||
            !sameTravelPosition(character.position, landing->position) || character.destinationSpawnType != landing->spawnType ||
            character.currentPrivateArea || character.currentPrivateAreaType != 0 || character.currentContentInstanceId != 0 || character.contentReturn ||
            admitted.zoneId != landing->zoneId || admitted.spawnType != landing->spawnType ||
            !sameTravelPosition(admitted.position, landing->position) || admitted.privateArea || admitted.privateAreaType != 0 || admitted.contentReturn)
        {
            return nullptr;
        }
        return live;
    };
    session = currentOwner();
    if (!session)
    {
        return AirshipLandingResult::Refused;
    }
    if (!session->airshipTravel->transaction)
    {
        session->airshipTravel->transactionSource = travelSource(*session);
        AirshipTransaction transaction;
        transaction.operationId             = NewAirshipOperationId();
        transaction.kind                    = AirshipOperationKind::MarkArrived;
        transaction.expectedBookingId       = pending.bookingId;
        transaction.expectedVersion         = pending.version;
        transaction.expectedState           = pending.state;
        transaction.expectedLastOperationId = pending.lastOperationId;
        transaction.registrationGeneration  = generation;
        session->airshipTravel->transaction = transaction;
        auto accepted                       = AcceptAirshipArrival(pending.characterId, transaction, *landing, CurrentMillisecondsUtc(), [&](const AirshipTransaction& attempted)
                                                                   {
                                                 auto* live = currentOwner();
                                                 if (!live || !live->airshipTravel->transaction || live->airshipTravel->transaction->operationId != transaction.operationId)
                                                 {
                                                     return false;
                                                 }
                                                 live->airshipTravel->transaction = attempted;
                                                 return true;
                                                                   });
        session                             = currentOwner();
        if (!session || !session->airshipTravel->transaction || session->airshipTravel->transaction->operationId != transaction.operationId)
        {
            return AirshipLandingResult::Refused;
        }
        session->airshipTravel->transaction = accepted.transaction;
    }
    const auto transaction = *session->airshipTravel->transaction;
    if (transaction.kind != AirshipOperationKind::MarkArrived || transaction.registrationGeneration != generation ||
        transaction.expectedBookingId != pending.bookingId || transaction.expectedVersion != pending.version ||
        transaction.expectedState != pending.state || transaction.expectedLastOperationId != pending.lastOperationId ||
        !transaction.immutableRequest || transaction.immutableRequest->state != AirshipFinancialState::Arrived)
    {
        return AirshipLandingResult::Refused;
    }
    // Only the exact attempted result confirms the coupled save. The position
    // read in that same fence is current, and may include movement after arrival.
    auto recovered = ReadAirshipOutcomeFenced(pending.characterId, &transaction);
    session        = currentOwner();
    if (session && session->airshipTravel->transaction && session->airshipTravel->transaction->operationId == transaction.operationId &&
        provenAirshipNotSaved(recovered, transaction, pending))
    {
        clearNotSavedAirshipTransaction(*session, transaction);
        return AirshipLandingResult::Refused;
    }
    if (!session || !recovered.Succeeded() || !recovered.character || !recovered.booking ||
        !session->airshipTravel->transaction || session->airshipTravel->transaction->operationId != transaction.operationId)
    {
        return AirshipLandingResult::Refused;
    }
    const auto& saved = *recovered.character;
    // Packet coordinates are FLOAT. This comparison only invalidates a stale
    // dispatch plan; it is never evidence that the transaction committed.
    const auto sameWirePosition = [](const CharacterPosition& a, const CharacterPosition& b)
    {
        return static_cast<float>(a.x) == static_cast<float>(b.x) && static_cast<float>(a.y) == static_cast<float>(b.y) &&
               static_cast<float>(a.z) == static_cast<float>(b.z) && static_cast<float>(a.rotation) == static_cast<float>(b.rotation);
    };
    const bool currentPlan = saved.EffectiveZoneId() == zoneId && sameWirePosition(saved.position, landing->position) &&
                             !saved.currentPrivateArea && saved.currentPrivateAreaType == 0 && !saved.contentReturn;
    applySavedTravelPlacement(*session, saved);
    session->airshipBooking     = std::move(recovered.booking);
    session->airshipPendingHeld = false;
    session->airshipTravel.reset();
    ReleaseAirshipPositionFence(pending.characterId, generation);
    runtime_.ContinuePeerLossAfterAirshipResolution(*session, context);
    return currentPlan ? AirshipLandingResult::Accepted : AirshipLandingResult::AcceptedReplanned;
}

AirshipQuoteResult MapRuntimeMovement::QuoteAirship(
    const CharacterCore& character,
    const std::uint32_t  attendantActorClassId,
    const std::uint8_t   destinationChoice,
    const bool           routeTicketAvailable) const
{
    const auto catalog = runtime_.luaRuntime_ != nullptr ? runtime_.luaRuntime_->GetAirshipCatalog() : nullptr;
    if (catalog == nullptr)
    {
        return { AirshipQuoteError::Refused, std::nullopt };
    }
    return MakeAirshipQuote(*catalog, character, attendantActorClassId, destinationChoice, routeTicketAvailable, ActiveMapSettings().airshipRequireLevel50);
}

AirshipRepositoryResult MapRuntimeMovement::FinishAirshipSave(std::uint32_t id, AirshipRepositoryResult result)
{
    auto* session = runtime_.sessions_.GetSession(id);
    if (!session || !session->character || session->registrationGeneration != result.transaction.registrationGeneration)
    {
        result.clientSends.clear();
        result.character.reset();
        result.error = AirshipBookingError::ResyncRequired;
        return result;
    }
    session->character->nextGeneratedServerItemIdFloor = std::max(session->character->nextGeneratedServerItemIdFloor, result.reservedItemIdFloor);
    if (result.resultCode == AirshipSaveResult::Unknown)
    {
        session->airshipInventoryStatus    = AirshipInventoryStatus::OutcomeUnknown;
        session->pendingAirshipTransaction = result.transaction;
        result.clientSends.clear();
        if (session->activeTradeTransaction)
        {
            const auto otherId  = session->activeTradeTransaction->otherTraderActorId;
            auto       canceled = runtime_.Inventory().CancelTradeTransaction(id);
            runtime_.AppendPendingSessionSends(id, std::move(canceled.clientSends));
            if (auto* other = runtime_.sessions_.GetSession(otherId); other && other->activeTradeTransaction)
            {
                auto peerCanceled = runtime_.Inventory().CancelTradeTransaction(otherId);
                runtime_.AppendPendingSessionSends(otherId, std::move(peerCanceled.clientSends));
            }
        }
        return result;
    }
    if (result.Succeeded() && result.character)
    {
        ApplyAirshipInventory(*session->character, *result.character, result.reservedItemIdFloor);
        session->airshipBooking = result.booking;
    }
    return result;
}

AirshipRepositoryResult MapRuntimeMovement::EnsureAirshipRecovered(std::uint32_t id)
{
    const MapRuntime::OperationScope operation(runtime_);
    if (runtime_.outerGenericVars_)
    {
        AirshipRepositoryResult held;
        held.resultCode = AirshipSaveResult::Unknown;
        held.error      = AirshipBookingError::ResyncRequired;
        held.dbStatus   = { db::DbError::TransactionFailed, "airship transaction refused inside owning Warp" };
        return held;
    }
    auto* session = runtime_.sessions_.GetSession(id);
    if (!session || !session->character)
    {
        return AirshipMissingSession();
    }
    const auto travelHeld = [&]
    {
        return (session->airshipTravel && session->airshipTravel->transaction) || session->airshipPendingHeld ||
               (session->airshipBooking && session->airshipBooking->state == AirshipFinancialState::TransferPending) ||
               AirshipPositionFenced(session->character->id);
    };
    const auto holdTravel = []
    {
        AirshipRepositoryResult held;
        held.resultCode = AirshipSaveResult::Unknown;
        held.error      = AirshipBookingError::ResyncRequired;
        held.dbStatus   = { db::DbError::TransactionFailed, "airship travel awaiting reconciliation" };
        return held;
    };
    // Travel must reconcile booking and placement together before financial application.
    if (travelHeld())
    {
        return holdTravel();
    }
    // A pending retainer transfer changed two owners; the player-only resync
    // below must not release its hold. TickInventoryReload reconciles it.
    if (session->pendingRetainerTransfer)
    {
        AirshipRepositoryResult held;
        held.resultCode = AirshipSaveResult::Unknown;
        held.error      = AirshipBookingError::ResyncRequired;
        held.dbStatus   = { db::DbError::TransactionFailed, "retainer transfer awaiting reconciliation" };
        return held;
    }
    const NormalInventoryOwner owner(*session);
    const auto                 generation = owner.generation;
    const bool                 resync     = !AirshipInventoryReady(*session);
    const auto                 pending    = session->pendingAirshipTransaction;
    // A recovered Deal or Undeal publishes only the changed packages with their
    // vacated slots, and the seller sign if the recovered rows flip it.
    const bool listingResync = resync && session->bazaarListingResync;
    const auto signWasOn     = BazaarSignFlags(*session->character);
    auto       result        = ReadAirshipOutcomeFenced(session->character->id, pending ? &*pending : nullptr);
    session                  = owner.Find(runtime_.sessions_);
    if (!session)
    {
        result.clientSends.clear();
        result.character.reset();
        result.error = AirshipBookingError::ResyncRequired;
        return result;
    }
    if (travelHeld() || (result.booking && result.booking->state == AirshipFinancialState::TransferPending))
    {
        return holdTravel();
    }
    if (result.resultCode == AirshipSaveResult::Unknown || result.resultCode == AirshipSaveResult::Conflict || !result.character)
    {
        if (pending)
        {
            session->airshipInventoryStatus = AirshipInventoryStatus::OutcomeUnknown;
        }
        return result;
    }
    const auto                reserved = pending ? pending->reservedItemIdFloor : 0;
    std::optional<MapSession> projected;
    // An award saved with the inventory write (self-repair EXP) is visible
    // only in the saved class rows, so the resync applies them as well.
    static_assert(std::has_unique_object_representations_v<CharacterClassExperience> &&
                  std::has_unique_object_representations_v<CharacterClassLevels>);
    bool          progressRecovered = false;
    std::uint16_t priorLevel        = 1;
    if (resync)
    {
        projected.emplace(*session);
        ApplyAirshipInventory(*projected->character, *result.character, reserved);
        // A lost save reply may have cleared the allocation with its item debit.
        projected->character->attributeAllocation = result.character->attributeAllocation;
        // Fenced recovery closes Trade before sending the inventory snapshot.
        for (auto& package : projected->character->itemPackages)
        {
            package.tradeQuantities.clear();
        }
        progressRecovered = std::memcmp(&projected->character->classExperience, &result.character->classExperience, sizeof(CharacterClassExperience)) != 0 ||
                            std::memcmp(&projected->character->classLevels, &result.character->classLevels, sizeof(CharacterClassLevels)) != 0;
        if (progressRecovered)
        {
            priorLevel = std::max<std::uint16_t>(
                session->character->classLevels.GetLevelForClassId(session->character->parameters.mainSkill).value_or(1), 1);
            projected->character->classExperience = result.character->classExperience;
            projected->character->classLevels     = result.character->classLevels;
            // The rested pool is saved with the EXP it boosted.
            projected->character->restBonus           = result.character->restBonus;
            projected->character->restBonusCheckpoint = result.character->restBonusCheckpoint;
        }
        std::vector<protocol::SubPacket> sends;
        const bool                       statsBuilt = runtime_.RecalculateCharacterStats(*projected->character);
        if (progressRecovered && statsBuilt)
        {
            runtime_.RefreshRestedExperienceRate(*projected->character);
            runtime_.RefreshBonusPointPolicy(*projected);
        }
        session = owner.Find(runtime_.sessions_);
        if (!session)
        {
            result.character.reset();
            result.error = AirshipBookingError::ResyncRequired;
            return result;
        }
        if (travelHeld())
        {
            return holdTravel();
        }
        const bool statsChanged = projected->character->parameters != session->character->parameters;
        const bool built        = statsBuilt && !TonicRecipientProjectionHeld(*session, projected->character->parameters) &&
                                  (listingResync ? BuildBazaarInventoryPublication(session->ActorId(), *projected->character, *session->character, sends)
                                                 : BuildInventoryResync(session->ActorId(), *projected->character, *session->character, sends, nullptr)) &&
                                  (!progressRecovered || (AppendCharaExperienceRefresh(sends, *projected->character) &&
                                                          AppendExpSkillPointUpdate(
                                                              sends,
                                                              session->ActorId(),
                                                              projected->character->parameters.mainSkill,
                                                              projected->character->classExperience.GetExperienceForClassId(projected->character->parameters.mainSkill).value_or(0)))) &&
                                  (!statsChanged || runtime_.AppendPlayerStatProperties(sends, *projected));
        session                 = owner.Find(runtime_.sessions_);
        if (!session)
        {
            result.character.reset();
            result.error = AirshipBookingError::ResyncRequired;
            return result;
        }
        if (travelHeld())
        {
            return holdTravel();
        }
        if (!built)
        {
            session->airshipInventoryStatus = AirshipInventoryStatus::CacheResyncRequired;
            result.error                    = AirshipBookingError::ResyncRequired;
            return result;
        }
        // Reject old action batches and offers; reload does not replay them.
        runtime_.ClearLuaEventCoroutineWaits(*session, "airship-inventory-reconciled");
        session = owner.Find(runtime_.sessions_);
        if (!session)
        {
            result.character.reset();
            result.error = AirshipBookingError::ResyncRequired;
            return result;
        }
        if (travelHeld())
        {
            return holdTravel();
        }
        if (session->activeTradeTransaction)
        {
            const auto otherId  = session->activeTradeTransaction->otherTraderActorId;
            auto       canceled = runtime_.Inventory().CancelTradeTransaction(id);
            runtime_.AppendPendingSessionSends(id, std::move(canceled.clientSends));
            if (auto* other = runtime_.sessions_.GetSession(otherId); other && other->activeTradeTransaction)
            {
                auto peerCanceled = runtime_.Inventory().CancelTradeTransaction(otherId);
                runtime_.AppendPendingSessionSends(otherId, std::move(peerCanceled.clientSends));
            }
        }
        result.clientSends = std::move(sends);
    }
    session = owner.Find(runtime_.sessions_);
    if (!session)
    {
        result.clientSends.clear();
        result.character.reset();
        result.error = AirshipBookingError::ResyncRequired;
        return result;
    }
    if (travelHeld())
    {
        return holdTravel();
    }
    ApplyAirshipInventory(*session->character, projected ? *projected->character : *result.character, reserved);
    applyStarterArcherArrowsMarker(*session->character, *result.character);
    if (projected)
    {
        session->character->attributeAllocation      = projected->character->attributeAllocation;
        session->character->parameters               = projected->character->parameters;
        session->character->battleTemp               = projected->character->battleTemp;
        session->character->foodBonuses              = std::move(projected->character->foodBonuses);
        session->character->attributeMedicineBonuses = std::move(projected->character->attributeMedicineBonuses);
        if (progressRecovered)
        {
            session->character->classExperience     = projected->character->classExperience;
            session->character->classLevels         = projected->character->classLevels;
            session->character->restBonus           = projected->character->restBonus;
            session->character->restBonusCheckpoint = projected->character->restBonusCheckpoint;
            session->character->restBonusExpRate    = projected->character->restBonusExpRate;
            session->bonusPointBudget               = projected->bonusPointBudget;
            session->bonusPointCap                  = projected->bonusPointCap;
            session->charaExperienceStep            = 0;
            session->charaExperiencePosition        = 0;
        }
        CopyPlayerParametersToBattleEntity(session->character->parameters, *session);
        runtime_.RefreshLuaPlayersInWorld();
        if (progressRecovered)
        {
            const ClassId       classId  = session->character->parameters.mainSkill;
            const std::uint16_t newLevel = std::max<std::uint16_t>(session->character->classLevels.GetLevelForClassId(classId).value_or(1), 1);
            if (newLevel != priorLevel)
            {
                // The rows are already applied, so a presentation failure is only logged.
                MapRuntimeResult levelUps;
                if (newLevel > priorLevel && !runtime_.AppendRecoveredLevelUp(levelUps, *session, classId, priorLevel, newLevel))
                {
                    ShowWarningFmt("airship inventory reload level-up publication failed: sessionId={}", id);
                }
                result.clientSends.insert(
                    result.clientSends.end(),
                    std::make_move_iterator(levelUps.clientSends.begin()),
                    std::make_move_iterator(levelUps.clientSends.end()));
                session = owner.Find(runtime_.sessions_);
                if (!session)
                {
                    result.clientSends.clear();
                    result.character.reset();
                    result.error = AirshipBookingError::ResyncRequired;
                    return result;
                }
                runtime_.PublishPlayerLevelToPeers(*session);
                runtime_.ReconcilePartyBonus(*session, true);
            }
        }
    }
    if (const auto held = runtime_.grandCompanyPromotionRecoveries_.find(session->character->id); held != runtime_.grandCompanyPromotionRecoveries_.end())
    {
        if (held->second == generation)
        {
            auto&       live    = *session->character;
            const auto& saved   = *result.character;
            live.gcCurrent      = saved.gcCurrent;
            live.gcRankLimsa    = saved.gcRankLimsa;
            live.gcRankGridania = saved.gcRankGridania;
            live.gcRankUldah    = saved.gcRankUldah;
            auto packet         = protocol::map::BuildSetGrandCompanyPacket(live.id, live.gcCurrent, live.gcRankLimsa, live.gcRankGridania, live.gcRankUldah);
            if (packet)
            {
                auto peerPacket         = *packet;
                packet->header.targetId = id;
                result.clientSends.push_back(std::move(*packet));
                peerPacket.header.targetId = 0;
                runtime_.BroadcastToZone(live.EffectiveZoneId(), { std::move(peerPacket) }, id, live.position, runtime_.SessionBroadcastScope(*session));
            }
            runtime_.luaPlayersInWorldStale_ = true;
        }
        runtime_.grandCompanyPromotionRecoveries_.erase(held);
    }
    session->airshipBooking = result.booking;
    if (pending)
    {
        session->pendingAirshipTransaction.reset();
    }
    session->airshipInventoryStatus = AirshipInventoryStatus::Current;
    if (listingResync)
    {
        session->bazaarListingResync = false;
        runtime_.Inventory().PublishBazaarSign(*session, signWasOn);
    }
    // An unknown chocobo issuance changed the key items and the chocobo row
    // together. Whichever reload route reads the saved outcome first applies
    // both and publishes the ownership once.
    if (const auto held = runtime_.chocoboIssuanceRecoveries_.find(session->character->id); held != runtime_.chocoboIssuanceRecoveries_.end())
    {
        if (held->second == session->registrationGeneration)
        {
            const auto& saved = result.character->chocobo;
            if (saved.hasChocobo && !session->character->chocobo.hasChocobo)
            {
                session->character->chocobo.hasChocobo        = true;
                session->character->chocobo.chocoboAppearance = saved.chocoboAppearance;
                session->character->chocobo.chocoboName       = saved.chocoboName;
                auto namePacket                               = protocol::map::BuildSetChocoboNamePacket(session->character->id, saved.chocoboName);
                auto hasPacket                                = protocol::map::BuildSetHasChocoboPacket(session->character->id, true);
                if (namePacket.has_value() && hasPacket.has_value())
                {
                    std::vector<protocol::SubPacket> published;
                    published.push_back(std::move(*namePacket));
                    published.push_back(std::move(*hasPacket));
                    runtime_.AppendPendingSessionSends(id, std::move(published));
                }
            }
        }
        runtime_.chocoboIssuanceRecoveries_.erase(held);
    }
    return result;
}

const ScriptActorLookupEntry* MapRuntimeMovement::BoardingAirshipAttendant(
    const MapSession& session, std::uint32_t actorClassId, std::uint32_t actorId) const
{
    if (!runtime_.scriptActorLookup_ || !session.character || !session.zoneInComplete || session.pendingZoneIn ||
        session.isLinkDead || session.guildleveSessionSuspended || session.character->jailOrigin ||
        session.character->currentContentInstanceId != 0 || session.character->contentReturn ||
        session.character->destinationZoneId != 0 || session.character->currentZoneId != session.zoneId)
    {
        return nullptr;
    }
    for (const auto& entry : runtime_.scriptActorLookup_->Entries())
    {
        if ((actorId != 0 && entry.actorId != actorId) || entry.spawn.actorClassId != actorClassId ||
            entry.spawn.zoneId != session.zoneId ||
            entry.spawn.privateAreaName != session.character->currentPrivateArea.value_or("") ||
            entry.spawn.privateAreaLevel != session.character->currentPrivateAreaType ||
            std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), entry.actorId) == session.streamedActorIds.end())
        {
            continue;
        }
        // UNESTABLISHED: no retail boarding radius. Use the current streamed origin actor.
        return &entry;
    }
    return nullptr;
}

MapLuaAirshipHandler MapRuntimeMovement::MakeAirshipHandlerForSession(
    MapRuntimeResult& result, const MapSession& source, std::uint32_t eventOwner)
{
    const auto id              = source.sessionId;
    const auto generation      = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    const auto characterId     = source.ActorId();
    const auto eventName       = source.currentEventName;
    const auto eventType       = source.currentEventType;
    return [this, &result, id, generation, worldGeneration, characterId, eventOwner, eventName, eventType](const MapLuaAirshipRequest& request)
    {
        if (request.operation.starts_with(kFerryCommandPrefix))
        {
            return RunFerryCommand(id, generation, worldGeneration, characterId, eventOwner, request);
        }
        MapLuaAirshipResult outcome;
        const auto          owner = [&]() -> MapSession*
        {
            auto* live = runtime_.sessions_.GetSession(id);
            return live && live->character && live->registrationGeneration == generation &&
                           live->worldRegistrationGeneration == worldGeneration && live->ActorId() == characterId &&
                           request.characterId == characterId && live->currentEventOwner == eventOwner &&
                           live->currentEventName == eventName && live->currentEventType == eventType &&
                           eventType == 1 && eventName == "talkDefault" &&
                           BoardingAirshipAttendant(*live, request.attendantClassId, eventOwner)
                       ? live
                       : nullptr;
        };
        auto*      live    = owner();
        const auto catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetAirshipCatalog() : nullptr;
        if (!live || !catalog || !catalog->Valid() || runtime_.outerGenericVars_ ||
            !runtime_.AuthorizeAdmissionTraffic(id, live->admissionStatus))
        {
            return outcome;
        }
        auto recovered = EnsureAirshipRecovered(id);
        live           = owner();
        if (!live)
        {
            return outcome;
        }
        result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(recovered.clientSends.begin()), std::make_move_iterator(recovered.clientSends.end()));
        if (!recovered.Succeeded() || !AirshipInventoryReady(*live))
        {
            outcome.status = "held";
            return outcome;
        }
        const bool booked = live->airshipBooking && live->airshipBooking->state == AirshipFinancialState::Booked;
        if (request.operation != "quote" && request.operation != "book")
        {
            return outcome;
        }
        if (booked)
        {
            outcome.status = "waiting";
            return outcome;
        }
        if (live->airshipBooking && live->airshipBooking->state != AirshipFinancialState::Refunded &&
            live->airshipBooking->state != AirshipFinancialState::Arrived)
        {
            outcome.status = "held";
            return outcome;
        }
        const auto hasTicket = [&](const AirshipRoute& route)
        {
            const auto* package = FindCharacterItemPackage(*live->character, 0);
            return route.ticketItemId && package && std::any_of(package->items.begin(), package->items.end(), [&](const auto& item)
                                                                {
                                                                    return item.itemId == *route.ticketItemId && item.quality == 1 && item.quantity > 0;
                                                                });
        };
        if (request.operation == "quote")
        {
            bool          any        = false;
            bool          allTickets = true;
            bool          usable     = false;
            std::uint64_t gil        = 0;
            if (const auto* currency = FindCharacterItemPackage(*live->character, 99))
            {
                for (const auto& item : currency->items)
                {
                    if (item.itemId == kGilItemId && item.quality == 1)
                    {
                        gil += item.quantity;
                    }
                }
            }
            for (const auto& route : catalog->Routes())
            {
                if (route.attendantActorClassId != request.attendantClassId)
                {
                    continue;
                }
                const auto quote = QuoteAirship(*live->character, request.attendantClassId, route.destinationChoice, hasTicket(route));
                if (!quote.Succeeded())
                {
                    return outcome;
                }
                any               = true;
                outcome.fare      = quote.quote->gilFare;
                const bool ticket = quote.quote->payment.kind == AirshipPaymentKind::Ticket;
                allTickets        = allTickets && ticket;
                usable            = usable || ticket || gil >= quote.quote->payment.amount;
            }
            if (any)
            {
                outcome.status = "quoted";
                if (usable)
                {
                    outcome.ticketState = allTickets;
                }
            }
            return outcome;
        }
        const auto* route = catalog->Route(request.attendantClassId, request.choice);
        if (!route)
        {
            return outcome;
        }
        const auto quote = QuoteAirship(*live->character, request.attendantClassId, request.choice, hasTicket(*route));
        if (!quote.Succeeded())
        {
            return outcome;
        }
        auto saved = BookAirship(id, *quote.quote, CurrentMillisecondsUtc());
        if (!owner())
        {
            return outcome;
        }
        result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(saved.clientSends.begin()), std::make_move_iterator(saved.clientSends.end()));
        outcome.status = saved.Succeeded() ? "booked" : saved.resultCode == AirshipSaveResult::NotSaved ? "refused"
                                                                                                        : "held";
        if (saved.Succeeded() && saved.booking)
        {
            if (auto* buyer = owner())
            {
                buyer->airshipBoarding = MapSession::AirshipBoarding{ saved.booking->bookingId };
            }
        }
        return outcome;
    };
}

void MapRuntimeMovement::TickAirshipJourney(std::uint32_t id, std::int64_t now)
{
    auto* session = runtime_.sessions_.GetSession(id);
    if (session && session->character && runtime_.luaRuntime_ && runtime_.scriptActorLookup_ && !session->isLinkDead &&
        session->zoneInComplete && !session->pendingZoneIn)
    {
        // The spawn hooks already play the current phase; replay them only when a window opens.
        const auto phase          = AirshipDockPhase(now);
        const bool changed        = session->airshipDockPhase != phase;
        const bool primed         = session->airshipDockPhase >= 0;
        session->airshipDockPhase = phase;
        if (changed && primed && phase % 3 != 0)
        {
            std::vector<std::uint32_t> ports;
            // The ferry docks' ship ports replay on the ferry's own windows.
            const auto ferryCatalog = runtime_.luaRuntime_->GetFerryCatalog();
            for (const auto& entry : runtime_.scriptActorLookup_->Entries())
            {
                if (entry.spawn.actorClassId == kShipPortActorClassId && entry.spawn.zoneId == session->zoneId &&
                    !(ferryCatalog && ferryCatalog->IsVisualPlacement(entry.spawn.uniqueId)) &&
                    std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), entry.actorId) !=
                        session->streamedActorIds.end())
                {
                    ports.push_back(entry.actorId);
                }
            }
            if (!ports.empty())
            {
                MapRuntimeResult result;
                result.scope = CaptureMapSessionScope(runtime_.sessions_, id);
                if (runtime_.DispatchActorSpawnHooks(result, *session, ports))
                {
                    runtime_.AppendPendingSessionSends(id, std::move(result.clientSends), result.scope);
                }
            }
        }
        session = runtime_.sessions_.GetSession(id);
    }
    if (session && (!session->airshipBooking ||
                    (session->airshipBooking->state != AirshipFinancialState::Booked && session->airshipBooking->state != AirshipFinancialState::TransferPending)))
    {
        session->airshipScene.reset();
    }
    // A rejected local landing has no client ZoneInComplete to wait for.
    const bool retryLanding = session && session->airshipScene && session->airshipTravel && session->airshipBooking &&
                              session->airshipScene->phase == AirshipSceneReceipt::Phase::Complete &&
                              session->airshipTravel->phase == MapAirshipTravelPhase::Held &&
                              session->airshipBooking->state == AirshipFinancialState::TransferPending;
    if (!session || !session->character || session->isLinkDead ||
        session->guildleveSessionSuspended || ((!session->zoneInComplete || session->pendingZoneIn) && !retryLanding))
    {
        return;
    }
    const auto registration = session->registrationGeneration;
    if (session->pendingAirshipTransaction && !session->airshipTravel && !session->airshipPendingHeld)
    {
        auto recovered = EnsureAirshipRecovered(id);
        session        = runtime_.sessions_.GetSession(id);
        if (!session || session->registrationGeneration != registration)
        {
            return;
        }
        runtime_.AppendPendingSessionSends(id, std::move(recovered.clientSends));
    }
    if (!session->airshipBooking)
    {
        session->airshipScene.reset();
        return;
    }
    const auto generation = session->registrationGeneration;
    const auto booking    = *session->airshipBooking;
    if (booking.state != AirshipFinancialState::Booked && booking.state != AirshipFinancialState::TransferPending)
    {
        session->airshipScene.reset();
    }
    const auto cancelScene = [&]
    {
        if (session->airshipScene && !CloseTransportScene(id, *session, *session->airshipScene))
        {
            return;
        }
        session->airshipScene.reset();
        session->airshipBoarding.reset();
        auto canceled = CancelAirshipBeforeTravel(id, booking.bookingId, booking.version, now);
        session       = runtime_.sessions_.GetSession(id);
        if (session && session->registrationGeneration == generation)
        {
            runtime_.AppendPendingSessionSends(id, std::move(canceled.clientSends));
        }
    };
    // An uncertain Prepare must reconcile before a Booked obligation can cancel.
    if (booking.state == AirshipFinancialState::Booked && !session->airshipTravel && session->airshipScene &&
        session->airshipScene->phase != AirshipSceneReceipt::Phase::Waiting &&
        now >= session->airshipScene->phaseDeadlineUtcMillis)
    {
        cancelScene();
        return;
    }
    if (!AirshipInventoryReady(*session))
    {
        return;
    }
    if (booking.state == AirshipFinancialState::Arrived || booking.state == AirshipFinancialState::Refunded)
    {
        return;
    }
    if (booking.state == AirshipFinancialState::RefundDue)
    {
        auto refund = TryRefundAirship(id, now);
        runtime_.AppendPendingSessionSends(id, std::move(refund.clientSends));
        return;
    }
    if ((booking.state == AirshipFinancialState::Booked || booking.state == AirshipFinancialState::TransferPending) && session->airshipScene &&
        session->airshipScene->phase == AirshipSceneReceipt::Phase::Complete)
    {
        MapRuntimeResult result;
        result.scope = CaptureMapSessionScope(runtime_.sessions_, id);
        ContinueAirshipJourney(result, id, now);
        runtime_.AppendPendingSessionSends(id, std::move(result.clientSends), result.scope);
        runtime_.QueuePendingBackendSends(id, result);
        runtime_.QueueZoneInSendsForSession(result, id);
        return;
    }
    if (booking.state != AirshipFinancialState::Booked)
    {
        return;
    }
    const auto* attendant = BoardingAirshipAttendant(*session, booking.quote.route.attendantActorClassId);
    // Without a live wait, a missed stored departure refunds the booking.
    // xivl-decomp:docs/event/airship-scene-sequence.md#waits-removal-and-connection-failures
    const bool missed = (!session->airshipScene && now > booking.departureUtcMillis) ||
                        (session->airshipScene && session->airshipScene->phase == AirshipSceneReceipt::Phase::Waiting &&
                         now >= booking.departureUtcMillis + kAirshipBoardingGraceMillis);
    if (missed || session->zoneId != booking.originZoneId || !attendant)
    {
        // A missing streamed actor can be initialization, not loss of origin eligibility.
        const ScriptActorLookupEntry* origin = nullptr;
        if (runtime_.scriptActorLookup_)
        {
            for (const auto& entry : runtime_.scriptActorLookup_->Entries())
            {
                if (entry.spawn.actorClassId == booking.quote.route.attendantActorClassId && entry.spawn.zoneId == session->zoneId)
                {
                    origin = &entry;
                    break;
                }
            }
        }
        if (!missed && !session->airshipScene && session->zoneId == booking.originZoneId && origin &&
            origin->spawn.privateAreaName == session->character->currentPrivateArea.value_or("") &&
            origin->spawn.privateAreaLevel == session->character->currentPrivateAreaType &&
            session->character->destinationZoneId == 0 && !session->character->jailOrigin &&
            session->character->currentContentInstanceId == 0 && !session->character->contentReturn)
        {
            return;
        }
        cancelScene();
        return;
    }
    if (session->airshipBoarding && session->airshipBoarding->bookingId != booking.bookingId)
    {
        session->airshipBoarding.reset();
    }
    if (session->airshipBoarding && !session->airshipBoarding->moving)
    {
        // A refused move leaves the paid booking in place for the next tick.
        if (session->currentEventOwner == 0)
        {
            BeginAirshipBoardingMove(id);
        }
        return;
    }
    if (!attendant ||
        (session->airshipScene && session->airshipScene->phase != AirshipSceneReceipt::Phase::Waiting) ||
        session->currentEventOwner != 0 || session->eventCoroutineWait || session->backgroundCoroutineWait ||
        !runtime_.luaRuntime_ || runtime_.luaRuntime_->AirshipSceneDirectorActorId() == 0)
    {
        return;
    }
    // Invite at the stored departure with the existing talk condition.
    // xivl-decomp:docs/event/airship-scene-sequence.md leaves invitation timing unbound.
    AirshipSceneReceipt receipt;
    receipt.bookingId                   = booking.bookingId;
    receipt.registrationGeneration      = generation;
    receipt.worldRegistrationGeneration = session->worldRegistrationGeneration;
    receipt.characterId                 = session->ActorId();
    receipt.attendantActorId            = attendant->actorId;
    receipt.eventName                   = std::string(kAirshipSceneEventName);
    receipt.eventType                   = kAirshipSceneEventType;
    receipt.lastNoticeSerial            = session->unknown0xCECount;
    receipt.phase                       = AirshipSceneReceipt::Phase::Waiting;
    session->airshipScene               = receipt;
    if (now < booking.departureUtcMillis)
    {
        return;
    }
    session->airshipScene->phase                  = AirshipSceneReceipt::Phase::Invited;
    session->airshipScene->phaseDeadlineUtcMillis = now + kAirshipScenePhaseTimeoutMillis;
    if (!InviteTransportScene(id, attendant->actorId, receipt))
    {
        session->airshipScene.reset();
    }
}

// A booked passenger waits at the origin city's authored boarding position in its public area.
void MapRuntimeMovement::BeginAirshipBoardingMove(std::uint32_t id)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto*                            session = runtime_.sessions_.GetSession(id);
    const auto                       catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetAirshipCatalog() : nullptr;
    const auto*                      dock    = catalog && session && session->character && session->airshipBooking ? catalog->Boarding(session->airshipBooking->originZoneId) : nullptr;
    if (!dock || !session->airshipBoarding)
    {
        return;
    }
    auto&            character = *session->character;
    const auto       before    = character.position;
    MapRuntimeResult result;
    result.scope = CaptureMapSessionScope(runtime_.sessions_, id);
    if (!ChangePlayerZone(result, id, dock->zoneId, dock->position, kAirshipBoardingSpawnType, std::nullopt, 0))
    {
        session = runtime_.sessions_.GetSession(id);
        if (session && session->character && !session->pendingZoneIn)
        {
            session->character->position             = before;
            session->character->destinationZoneId    = 0;
            session->character->destinationSpawnType = 0;
        }
        return;
    }
    session = runtime_.sessions_.GetSession(id);
    if (session && session->airshipBoarding)
    {
        session->airshipBoarding->moving = true;
    }
    runtime_.AppendPendingSessionSends(id, std::move(result.clientSends), result.scope);
    runtime_.QueuePendingBackendSends(id, result);
    runtime_.QueueZoneInSendsForSession(result, id);
}

bool MapRuntimeMovement::InviteTransportScene(
    const std::uint32_t id, const std::uint32_t attendantActorId, const TransportSceneReceipt& receipt)
{
    if (!runtime_.luaRuntime_)
    {
        return false;
    }
    // The notice kick needs the attendant's matching condition and a bound director, then a leading True.
    // xivl-decomp:docs/event/kick-order-event-receiver.md
    std::vector<std::uint8_t> kickParams;
    protocol::game::support::AppendLuaBoolean(kickParams, true);
    protocol::game::support::AppendLuaEnd(kickParams);
    const auto director   = runtime_.luaRuntime_->AirshipSceneDirectorActorId();
    auto       condition  = runtime_.SetNoticeEventCondition(id, attendantActorId, receipt.eventName, 0, 0);
    auto       bind       = runtime_.ActorInstantiate(id, director, kAirshipSceneDirectorName, kAirshipSceneDirectorName);
    auto       invitation = runtime_.KickEvent(id, attendantActorId, receipt.eventName, receipt.eventType, kickParams);
    if (!condition.Succeeded() || !bind.Succeeded() || !invitation.Succeeded())
    {
        return false;
    }
    std::vector<protocol::SubPacket> sends;
    for (auto* part : { &condition, &bind, &invitation })
    {
        for (auto& packet : part->clientSends)
        {
            packet.header.targetId = id;
            sends.push_back(std::move(packet));
        }
    }
    runtime_.AppendPendingSessionSends(id, std::move(sends));
    return true;
}

bool MapRuntimeMovement::CloseTransportScene(
    const std::uint32_t id, MapSession& session, const TransportSceneReceipt& receipt)
{
    if (session.currentEventOwner == receipt.attendantActorId && session.currentEventName == receipt.eventName)
    {
        // A pending notice block needs selector 3 to be removed; selector 0 leaves it.
        // xivl-decomp:docs/event/server-order-talk-admission.md#endevent-selector
        auto ended = runtime_.EndCurrentEvent(id, session.currentEventType == kAirshipPendingNoticeType ? 3 : 0);
        if (!ended.Succeeded())
        {
            return false;
        }
        runtime_.AppendPendingSessionSends(id, std::move(ended.clientSends));
    }
    else if (receipt.phase == TransportSceneReceipt::Phase::Invited)
    {
        // A lost EventStart can still leave the kicked type-55 block pending.
        // xivl-decomp:docs/event/server-order-talk-admission.md#endevent-selector
        auto ended = protocol::map::BuildEndEventPacket(session.ActorId(), receipt.attendantActorId, receipt.eventName, kAirshipPendingNoticeType, 0, 3);
        if (ended)
        {
            ended->header.targetId = id;
            runtime_.AppendPendingSessionSends(id, { std::move(*ended) });
        }
    }
    return true;
}

bool MapRuntimeMovement::AdmitTransportSceneStart(
    MapRuntimeResult& result, MapSession& session, const TransportSceneReceipt& receipt)
{
    if (session.currentEventOwner != receipt.attendantActorId || session.currentEventName != receipt.eventName ||
        (session.currentEventType != receipt.eventType && session.currentEventType != kAirshipPendingNoticeType))
    {
        // Selector 0 leaves a pending notice block untouched; selector 3 removes it.
        // xivl-decomp:docs/event/server-order-talk-admission.md#endevent-selector
        auto ended = runtime_.EndCurrentEvent(session.sessionId, session.currentEventType == kAirshipPendingNoticeType ? 3 : 0);
        result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(ended.clientSends.begin()), std::make_move_iterator(ended.clientSends.end()));
        if (receipt.phase == TransportSceneReceipt::Phase::Playing)
        {
            session.currentEventOwner        = receipt.attendantActorId;
            session.currentEventName         = receipt.eventName;
            session.currentEventType         = receipt.eventType;
            session.currentEventTriggerActor = session.ActorId();
        }
        return true;
    }
    if (session.currentEventType == kAirshipPendingNoticeType)
    {
        // Admit the invitation once; discard a duplicate pending block.
        // xivl-decomp:docs/event/server-order-talk-admission.md#endevent-selector
        auto admitted = runtime_.EndCurrentEvent(session.sessionId, receipt.phase == TransportSceneReceipt::Phase::Invited ? 2 : 3);
        result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(admitted.clientSends.begin()), std::make_move_iterator(admitted.clientSends.end()));
        if (receipt.phase == TransportSceneReceipt::Phase::Playing)
        {
            session.currentEventOwner        = receipt.attendantActorId;
            session.currentEventName         = receipt.eventName;
            session.currentEventType         = receipt.eventType;
            session.currentEventTriggerActor = session.ActorId();
        }
        return true;
    }
    return false;
}

void MapRuntimeMovement::DelegateTransportScene(
    MapRuntimeResult&                             result,
    MapSession&                                   session,
    TransportSceneReceipt&                        receipt,
    const std::string_view                        function,
    const std::initializer_list<std::string_view> scenes,
    const std::int64_t                            timeoutMillis)
{
    const auto director = runtime_.luaRuntime_ ? runtime_.luaRuntime_->AirshipSceneDirectorActorId() : 0;
    if (director == 0)
    {
        return;
    }
    std::vector<std::uint8_t> params;
    namespace wire = protocol::game::support;
    wire::AppendLuaActor(params, session.ActorId());
    wire::AppendLuaActor(params, director);
    wire::AppendLuaString(params, function);
    for (const auto scene : scenes)
    {
        wire::AppendLuaString(params, scene);
    }
    wire::AppendLuaEnd(params);
    auto delegated = runtime_.RunCurrentEventFunction(session.sessionId, "delegateEvent", params);
    if (delegated.Succeeded())
    {
        receipt.phase                  = TransportSceneReceipt::Phase::Playing;
        receipt.phaseDeadlineUtcMillis = static_cast<std::int64_t>(CurrentMillisecondsUtc()) + timeoutMillis;
        receipt.lastNoticeSerial       = session.unknown0xCECount;
        result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(delegated.clientSends.begin()), std::make_move_iterator(delegated.clientSends.end()));
    }
}

void MapRuntimeMovement::AdvanceTransportScene(
    TransportSceneReceipt& receipt, const MapSceneNotice& notice, const std::string_view expectedScene, const std::int64_t timeoutMillis)
{
    if (notice.sceneName != expectedScene || !notice.selector)
    {
        return;
    }
    // Require this scene's play notice before its result, in pair order.
    // xivl-decomp:docs/net/ferry-scene-notice-producer.md#complete-copied-span-and-field-boundary
    // UNESTABLISHED: the wire has no authenticated invocation or booking discriminator.
    if (*notice.selector == 0 && !receipt.playSeen)
    {
        receipt.playSeen         = true;
        receipt.lastNoticeSerial = notice.serial;
        return;
    }
    if ((*notice.selector != 1 && *notice.selector != 2) || !receipt.playSeen)
    {
        return;
    }
    // Play, cancel and accepted skip all complete a scene.
    // xivl-decomp:docs/net/ferry-scene-notice-producer.md#selector-producers-and-local-results
    // maps a skip callback to selector 1 and a non-skip callback to selector 2.
    receipt.lastNoticeSerial       = notice.serial;
    receipt.playSeen               = false;
    receipt.phaseDeadlineUtcMillis = static_cast<std::int64_t>(CurrentMillisecondsUtc()) + timeoutMillis;
    ++receipt.sceneIndex;
}

bool MapRuntimeMovement::HandleAirshipEventStart(MapRuntimeResult& result, MapSession& session)
{
    if (session.airshipScene && (!session.airshipBooking ||
                                 (session.airshipBooking->state != AirshipFinancialState::Booked && session.airshipBooking->state != AirshipFinancialState::TransferPending)))
    {
        session.airshipScene.reset();
    }
    if (!session.airshipScene || session.airshipScene->phase == AirshipSceneReceipt::Phase::Waiting)
    {
        return false;
    }
    auto& receipt = *session.airshipScene;
    if (receipt.registrationGeneration != session.registrationGeneration ||
        receipt.worldRegistrationGeneration != session.worldRegistrationGeneration || receipt.characterId != session.ActorId() ||
        receipt.bookingId != session.airshipBooking->bookingId)
    {
        session.airshipScene.reset();
        return false;
    }
    if (AdmitTransportSceneStart(result, session, receipt))
    {
        return true;
    }
    if (receipt.phase != AirshipSceneReceipt::Phase::Invited ||
        static_cast<std::int64_t>(CurrentMillisecondsUtc()) < session.airshipBooking->departureUtcMillis ||
        !BoardingAirshipAttendant(session, session.airshipBooking->quote.route.attendantActorClassId, receipt.attendantActorId))
    {
        return true;
    }
    DelegateTransportScene(result, session, receipt, "eventDeparture", { session.airshipBooking->quote.route.departureScene, session.airshipBooking->quote.route.arrivalScene }, kAirshipScenePhaseTimeoutMillis);
    return true;
}

void MapRuntimeMovement::ConsumeAirshipSceneNotice(std::uint32_t id, const MapSceneNotice& notice)
{
    auto* session = runtime_.sessions_.GetSession(id);
    if (!session || !session->character || !session->airshipScene || !session->airshipBooking)
    {
        return;
    }
    auto&       receipt = *session->airshipScene;
    const auto& booking = *session->airshipBooking;
    if (receipt.phase != AirshipSceneReceipt::Phase::Playing || booking.state != AirshipFinancialState::Booked ||
        receipt.bookingId != booking.bookingId ||
        receipt.characterId != session->ActorId() || receipt.registrationGeneration != session->registrationGeneration ||
        receipt.worldRegistrationGeneration != session->worldRegistrationGeneration ||
        receipt.sceneIndex > 1 || notice.operands.size() != 0x28 || notice.registrationGeneration != receipt.registrationGeneration || notice.serial <= receipt.lastNoticeSerial ||
        notice.eventOwner != receipt.attendantActorId || notice.eventName != receipt.eventName || notice.eventType != receipt.eventType ||
        session->currentEventOwner != receipt.attendantActorId || session->currentEventName != receipt.eventName ||
        session->currentEventType != receipt.eventType || static_cast<std::int64_t>(CurrentMillisecondsUtc()) < booking.departureUtcMillis ||
        !BoardingAirshipAttendant(*session, booking.quote.route.attendantActorClassId, receipt.attendantActorId))
    {
        return;
    }
    AdvanceTransportScene(receipt, notice, receipt.sceneIndex == 0 ? booking.quote.route.departureScene : booking.quote.route.arrivalScene, kAirshipScenePhaseTimeoutMillis);
    // The result pair only arms the landing. The scene call returns with a void EventUpdate, and
    // that reply ends the event and lands; the phase deadline cancels without it.
    // xivl-decomp:docs/event/airship-scene-sequence.md#playback-return-and-event-correlation
}

void MapRuntimeMovement::ContinueAirshipJourney(MapRuntimeResult& result, std::uint32_t id, std::int64_t now)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto*                            session = runtime_.sessions_.GetSession(id);
    if (!session || !session->character || !session->airshipBooking || !session->airshipScene || runtime_.outerGenericVars_)
    {
        return;
    }
    const auto receipt = *session->airshipScene;
    const auto owner   = [&]() -> MapSession*
    {
        auto* live = runtime_.sessions_.GetSession(id);
        return live && live->character && live->ActorId() == receipt.characterId &&
                       live->registrationGeneration == receipt.registrationGeneration &&
                       live->worldRegistrationGeneration == receipt.worldRegistrationGeneration &&
                       live->airshipScene && live->airshipScene->bookingId == receipt.bookingId &&
                       live->airshipScene->phase == AirshipSceneReceipt::Phase::Complete &&
                       live->airshipBooking && live->airshipBooking->bookingId == receipt.bookingId &&
                       !live->isLinkDead && !live->guildleveSessionSuspended &&
                       runtime_.AuthorizeAdmissionTraffic(id, live->admissionStatus)
                   ? live
                   : nullptr;
    };
    session = owner();
    if (!session)
    {
        return;
    }
    if (session->currentEventOwner != 0)
    {
        if (session->currentEventOwner != receipt.attendantActorId || session->currentEventName != receipt.eventName ||
            session->currentEventType != receipt.eventType)
        {
            return;
        }
        auto ended = runtime_.EndCurrentEvent(id);
        if (!ended.Succeeded())
        {
            return;
        }
        result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(ended.clientSends.begin()), std::make_move_iterator(ended.clientSends.end()));
    }
    if (session->airshipBooking->state == AirshipFinancialState::Booked && !session->airshipTravel)
    {
        const auto booking = *session->airshipBooking;
        if (session->zoneId != booking.originZoneId ||
            !BoardingAirshipAttendant(*session, booking.quote.route.attendantActorClassId, receipt.attendantActorId))
        {
            auto canceled = CancelAirshipBeforeTravel(id, booking.bookingId, booking.version, now);
            session       = owner();
            if (session)
            {
                result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(canceled.clientSends.begin()), std::make_move_iterator(canceled.clientSends.end()));
                if (canceled.Succeeded())
                {
                    session->airshipScene.reset();
                }
            }
            return;
        }
        if (now < booking.departureUtcMillis || AirshipPositionFenced(receipt.characterId) ||
            HasQueuedZoneRequest(id, 0) || runtime_.pendingParticipantReturns_.contains(id))
        {
            return;
        }
        // A connected client re-stages its position several times a second and the periodic
        // flush runs every few seconds, so a clean slot cannot be awaited. Persist this
        // registration's own slot now; an older registration's slot stays a competing writer.
        if (const auto slot = dirtyPositionSlots_.find(receipt.characterId); slot != dirtyPositionSlots_.end())
        {
            const auto pending = slot->second;
            if (pending.registrationGeneration != receipt.registrationGeneration ||
                !SavePendingPosition(receipt.characterId, pending, PositionSaveRouting::Live).Succeeded())
            {
                return;
            }
            dirtyPositionSlots_.erase(receipt.characterId);
            session = owner();
            if (!session || !session->airshipBooking || session->airshipBooking->bookingId != booking.bookingId ||
                session->airshipBooking->version != booking.version)
            {
                return;
            }
        }
        const auto         before = travelSource(*session);
        AirshipTransaction transaction;
        transaction.operationId             = NewAirshipOperationId();
        transaction.kind                    = AirshipOperationKind::PrepareTransfer;
        transaction.expectedBookingId       = booking.bookingId;
        transaction.expectedVersion         = booking.version;
        transaction.expectedState           = booking.state;
        transaction.expectedLastOperationId = booking.lastOperationId;
        transaction.registrationGeneration  = receipt.registrationGeneration;
        session->airshipTravel.emplace();
        session->airshipTravel->transactionSource = before;
        session->airshipTravel->transaction       = transaction;
        session->airshipPendingHeld               = true;
        InstallAirshipPositionFence(receipt.characterId, receipt.registrationGeneration, {});
        auto pending = PrepareAirshipTransfer(receipt.characterId, transaction, before.placement, now, [&](const AirshipTransaction& retained)
                                              {
                                                  auto* live = owner();
                                                  if (!live || !live->airshipTravel || !live->airshipTravel->transaction ||
                                                      live->airshipTravel->transaction->operationId != transaction.operationId ||
                                                      !sameTravelSource(travelSource(*live), before) || !sameTravelBooking(*live->airshipBooking, booking) ||
                                                      !BoardingAirshipAttendant(*live, booking.quote.route.attendantActorClassId, receipt.attendantActorId) ||
                                                      !retained.immutableRequest || HasQueuedZoneRequest(id, 0) || runtime_.pendingParticipantReturns_.contains(id))
                                                  {
                                                      return false;
                                                  }
                                                  const auto&                                saved = *retained.immutableRequest;
                                                  const bahamut::ipc::AirshipTransferContext context{ receipt.characterId, saved.bookingId.words[0], saved.bookingId.words[1], saved.version, saved.lastOperationId.words[0], saved.lastOperationId.words[1] };
                                                  live->airshipTravel->transaction = retained;
                                                  live->airshipTravel->context     = context;
                                                  InstallAirshipPositionFence(receipt.characterId, receipt.registrationGeneration, context);
                                                  return true;
                                              });
        session      = owner();
        if (!session || !session->airshipTravel || !session->airshipTravel->transaction ||
            session->airshipTravel->transaction->operationId != transaction.operationId)
        {
            return;
        }
        session->airshipTravel->transaction = pending.transaction;
        if (!pending.transaction.immutableRequest)
        {
            // Without a retained request, neither result reached a prepare save.
            if (pending.resultCode == AirshipSaveResult::NotSaved || pending.resultCode == AirshipSaveResult::Conflict)
            {
                session->airshipTravel.reset();
                session->airshipPendingHeld = false;
                ReleaseAirshipPositionFence(receipt.characterId, receipt.registrationGeneration);
            }
            return;
        }
    }
    session = owner();
    if (!session || !session->airshipTravel)
    {
        return;
    }
    if (session->airshipTravel->transaction)
    {
        ReconcileAirshipTravelTransaction(id);
        session = owner();
    }
    if (!session || !session->airshipTravel || session->airshipTravel->transaction ||
        session->airshipTravel->phase != MapAirshipTravelPhase::Held ||
        session->airshipBooking->state != AirshipFinancialState::TransferPending)
    {
        return;
    }
    const auto landing = PendingAirshipLanding(*session->airshipBooking, session->airshipTravel->context);
    if (!landing)
    {
        return;
    }
    if (!runtime_.zoneRegistry_.GetZone(landing->zoneId))
    {
        session->airshipTravel->phase         = MapAirshipTravelPhase::Requested;
        session->airshipTravel->refusalSource = travelSource(*session);
        const auto& position                  = landing->position;
        const auto  request                   = CreateZoneChangeRequest(id, { landing->zoneId, landing->spawnType, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation) }, session->airshipTravel->context);
        if (request.requestId.Valid())
        {
            result.backendSends.push_back(request);
        }
        else
        {
            session->airshipTravel->phase = MapAirshipTravelPhase::Held;
        }
        return;
    }
    session->airshipTravel->phase   = MapAirshipTravelPhase::Landing;
    session->airshipTravel->landing = *landing;
    if (!ChangePlayerZone(result, id, landing->zoneId, landing->position, landing->spawnType, landing->privateArea, landing->privateAreaType))
    {
        session = owner();
        if (session && session->airshipTravel)
        {
            session->airshipTravel->phase = MapAirshipTravelPhase::Held;
        }
    }
}

AirshipRepositoryResult MapRuntimeMovement::BookAirship(std::uint32_t id, const AirshipQuote& quote, std::int64_t now)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto                             recovered = EnsureAirshipRecovered(id);
    auto*                            session   = runtime_.sessions_.GetSession(id);
    if (!session || !session->character)
    {
        return AirshipMissingSession();
    }
    if (recovered.error != AirshipBookingError::None || !AirshipInventoryReady(*session))
    {
        return recovered;
    }
    const auto catalog   = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetAirshipCatalog() : nullptr;
    const auto departure = catalog ? NextAirshipDepartureUtcMillis(catalog->Schedule(), now) : std::nullopt;
    if (!departure)
    {
        recovered.resultCode = AirshipSaveResult::NotSaved;
        recovered.error      = AirshipBookingError::InvalidRequest;
        return recovered;
    }
    AirshipTransaction transaction;
    transaction.operationId            = NewAirshipOperationId();
    transaction.kind                   = AirshipOperationKind::Book;
    transaction.registrationGeneration = session->registrationGeneration;
    if (session->airshipBooking)
    {
        transaction.expectedBookingId = session->airshipBooking->bookingId;
        transaction.expectedVersion   = session->airshipBooking->version;
        transaction.expectedState     = session->airshipBooking->state;
    }
    AirshipBooking booking;
    booking.characterId          = session->character->id;
    booking.bookingId            = transaction.operationId;
    booking.bookedUtcMillis      = now;
    booking.updatedUtcMillis     = now;
    booking.departureUtcMillis   = *departure;
    booking.originZoneId         = session->zoneId;
    booking.quote                = quote;
    transaction.immutableRequest = booking;
    auto result                  = FinishAirshipSave(id, SaveAirshipInventoryOperation(booking.characterId, transaction, catalog.get(), &*session->character, ActiveMapSettings().airshipRequireLevel50));
    session                      = runtime_.sessions_.GetSession(id);
    if (session && session->character && session->registrationGeneration == transaction.registrationGeneration)
    {
        result.clientSends.insert(result.clientSends.begin(),
                                  std::make_move_iterator(recovered.clientSends.begin()),
                                  std::make_move_iterator(recovered.clientSends.end()));
    }
    else
    {
        result.clientSends.clear();
    }
    return result;
}

AirshipRepositoryResult MapRuntimeMovement::CancelAirshipBeforeTravel(std::uint32_t id, AirshipOperationId bookingId, std::uint64_t version, std::int64_t now)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto                             recovered = EnsureAirshipRecovered(id);
    auto*                            session   = runtime_.sessions_.GetSession(id);
    if (!session || !session->character)
    {
        return AirshipMissingSession();
    }
    if (recovered.error != AirshipBookingError::None || !AirshipInventoryReady(*session))
    {
        return recovered;
    }
    if (!session->airshipBooking || session->airshipBooking->bookingId != bookingId || session->airshipBooking->version != version)
    {
        recovered.resultCode = AirshipSaveResult::Conflict;
        recovered.error      = AirshipBookingError::StaleBooking;
        return recovered;
    }
    AirshipTransaction transaction;
    transaction.operationId                        = NewAirshipOperationId();
    transaction.kind                               = AirshipOperationKind::MarkRefundDue;
    transaction.expectedBookingId                  = bookingId;
    transaction.expectedVersion                    = version;
    transaction.expectedState                      = AirshipFinancialState::Booked;
    transaction.registrationGeneration             = session->registrationGeneration;
    transaction.immutableRequest                   = session->airshipBooking;
    transaction.immutableRequest->updatedUtcMillis = now;
    auto result                                    = FinishAirshipSave(id, SaveAirshipInventoryOperation(session->ActorId(), transaction, nullptr, &*session->character, false));
    session                                        = runtime_.sessions_.GetSession(id);
    if (session && session->character && session->registrationGeneration == transaction.registrationGeneration)
    {
        result.clientSends.insert(result.clientSends.begin(), std::make_move_iterator(recovered.clientSends.begin()), std::make_move_iterator(recovered.clientSends.end()));
    }
    else
    {
        result.clientSends.clear();
    }
    return result;
}

AirshipRepositoryResult MapRuntimeMovement::TryRefundAirship(std::uint32_t id, std::int64_t now)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto                             recovered = EnsureAirshipRecovered(id);
    auto*                            session   = runtime_.sessions_.GetSession(id);
    if (!session || !session->character)
    {
        return AirshipMissingSession();
    }
    if (recovered.error != AirshipBookingError::None || !AirshipInventoryReady(*session))
    {
        return recovered;
    }
    if (!session->airshipBooking || session->airshipBooking->state != AirshipFinancialState::RefundDue)
    {
        recovered.resultCode = AirshipSaveResult::Conflict;
        recovered.error      = AirshipBookingError::StaleBooking;
        return recovered;
    }
    AirshipTransaction transaction;
    transaction.operationId                        = NewAirshipOperationId();
    transaction.kind                               = AirshipOperationKind::Refund;
    transaction.expectedBookingId                  = session->airshipBooking->bookingId;
    transaction.expectedVersion                    = session->airshipBooking->version;
    transaction.expectedState                      = AirshipFinancialState::RefundDue;
    transaction.registrationGeneration             = session->registrationGeneration;
    transaction.immutableRequest                   = session->airshipBooking;
    transaction.immutableRequest->updatedUtcMillis = now;
    auto result                                    = FinishAirshipSave(id, SaveAirshipInventoryOperation(session->ActorId(), transaction, nullptr, &*session->character, false));
    session                                        = runtime_.sessions_.GetSession(id);
    if (session && session->character && session->registrationGeneration == transaction.registrationGeneration)
    {
        result.clientSends.insert(result.clientSends.begin(), std::make_move_iterator(recovered.clientSends.begin()), std::make_move_iterator(recovered.clientSends.end()));
    }
    else
    {
        result.clientSends.clear();
    }
    return result;
}

} // namespace bahamut::map
