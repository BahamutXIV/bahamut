#include "map_runtime.h"

#include "actor/system_actor_spawn.h"
#include "map_runtime_internal.h"
#include "map_runtime_movement.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x00d9_play_bg_animation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

// The ferry scenes start from a client-order notice kick on the attendant, like the airship's.
constexpr std::string_view kFerrySceneEventName = "ferryTravel";
// The client arrival type of a server-initiated NPC warp.
constexpr std::uint8_t kFerryWaitingSpawnType = 10;
// The client's pending notice block, answered before the scene's own event starts.
constexpr std::uint8_t kFerryPendingNoticeType = 55;
// The dock ship ports and the deck route-land objects replay their animation at these windows.
// xivl-decomp:docs/resource/ferry-door-schedulers.md, section "Scripted map-object selectors".
constexpr std::uint32_t kShipPortActorClassId    = 5900011;
constexpr std::uint32_t kRouteLandInClassId      = 5900013;
constexpr std::uint32_t kRouteLandOutClassId     = 5900014;
constexpr std::int64_t  kFerryVisualCycleSeconds = 600;
// A deck zone-in this soon after a departure hears the casting-off text. One within the first
// seconds of a cycle is a late arrival of the sailing before, since the departure scene is longer.
constexpr std::int64_t kFreshSailingSeconds = 60;
constexpr std::int64_t kLateArrivalSeconds  = 15;

// Counts the animation windows of one class since the epoch. Ports change at second 300 of a
// cycle, route-land out ends at 240 and route-land in starts at 360, and each restarts at 0.
std::int64_t FerryVisualWindow(const std::uint32_t actorClassId, const std::int64_t seconds)
{
    const std::int64_t boundary = actorClassId == kShipPortActorClassId ? 300 : (actorClassId == kRouteLandOutClassId ? 240 : 360);
    return (seconds / kFerryVisualCycleSeconds) * 2 + (seconds % kFerryVisualCycleSeconds >= boundary ? 1 : 0);
}

TransportSceneReceipt MakeFerryReceipt(const MapSession& session, const std::uint32_t attendantActorId, const std::int64_t deadlineMillis)
{
    TransportSceneReceipt receipt;
    receipt.registrationGeneration      = session.registrationGeneration;
    receipt.worldRegistrationGeneration = session.worldRegistrationGeneration;
    receipt.characterId                 = session.ActorId();
    receipt.attendantActorId            = attendantActorId;
    receipt.eventName                   = std::string(kFerrySceneEventName);
    receipt.eventType                   = kTransportSceneEventType;
    receipt.lastNoticeSerial            = session.unknown0xCECount;
    receipt.phase                       = TransportSceneReceipt::Phase::Invited;
    receipt.phaseDeadlineUtcMillis      = deadlineMillis;
    return receipt;
}

bool SceneEventIsOpen(const MapSession& session, const TransportSceneReceipt& receipt)
{
    return session.currentEventOwner == receipt.attendantActorId && session.currentEventName == receipt.eventName &&
           session.currentEventType == receipt.eventType;
}

bool Idle(const MapSession& session)
{
    return session.currentEventOwner == 0 && !session.eventCoroutineWait && !session.backgroundCoroutineWait;
}

} // namespace

const ScriptActorLookupEntry* MapRuntimeMovement::DeckSteersman(
    const MapSession& session, const FerryCatalog& catalog, const FerryRoute& route) const
{
    if (!runtime_.scriptActorLookup_ || !session.character)
    {
        return nullptr;
    }
    for (const auto& entry : runtime_.scriptActorLookup_->Entries())
    {
        // The steersman standing on the passenger's ship is the one on the same side of the centre line.
        if (entry.spawn.actorClassId == catalog.SteersmanActorClassId() && entry.spawn.zoneId == session.zoneId &&
            entry.spawn.privateAreaName == session.character->currentPrivateArea.value_or("") &&
            (entry.spawn.position.z < 0) == (route.deck.z < 0) &&
            std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), entry.actorId) != session.streamedActorIds.end())
        {
            return &entry;
        }
    }
    return nullptr;
}

bool MapRuntimeMovement::AnnounceFerryText(
    const std::uint32_t id, const FerryCatalog& catalog, const FerryRoute& route, const std::uint16_t textId)
{
    const auto* session  = runtime_.sessions_.GetSession(id);
    const auto  director = runtime_.luaRuntime_ ? runtime_.luaRuntime_->AirshipSceneDirectorActorId() : 0;
    // The DftSrt text sheet owns the line and the steersman on the passenger's ship speaks it, so
    // nothing goes out, and nothing counts as delivered, until he is streamed.
    const auto* steersman = session ? DeckSteersman(*session, catalog, route) : nullptr;
    if (!steersman || director == 0)
    {
        return false;
    }
    auto sent = runtime_.SendGameMessageWithActor(id, kWorldMasterActorId, steersman->actorId, director, textId, static_cast<std::uint8_t>(protocol::map::kMessageTypeSystem));
    if (!sent.Succeeded())
    {
        return false;
    }
    for (auto& packet : sent.clientSends)
    {
        packet.header.targetId = id;
    }
    runtime_.AppendPendingSessionSends(id, std::move(sent.clientSends));
    return true;
}

bool MapRuntimeMovement::TransferFerryPassenger(
    MapRuntimeResult& result, const std::uint32_t id, const std::uint32_t zoneId, const CharacterPosition& position, const std::uint8_t spawnType)
{
    if (runtime_.zoneRegistry_.GetZone(zoneId))
    {
        return ChangePlayerZone(result, id, zoneId, position, spawnType, std::nullopt, 0);
    }
    // A zone another map process owns goes through the world.
    const auto request = CreateZoneChangeRequest(id, { zoneId, spawnType, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation) });
    if (!request.requestId.Valid())
    {
        return false;
    }
    AppendMapBackendSend(result, result.scope, request);
    return true;
}

// A registered passenger waits at the origin dock's pad.
// A passenger leaving the deck lands there too.
void MapRuntimeMovement::BeginFerryMove(const std::uint32_t id, const FerryRoute& route)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto*                            session = runtime_.sessions_.GetSession(id);
    if (!session || !session->character || !session->ferryVoyage)
    {
        return;
    }
    const auto before = session->character->position;
    // A remote origin keeps the voyage where it is until the world moves the session.
    // A refusal retries.
    const bool         remote  = runtime_.zoneRegistry_.GetZone(route.originZoneId) == nullptr;
    const std::int64_t realNow = static_cast<std::int64_t>(CurrentMillisecondsUtc() / 1000);
    if (remote && session->ferryVoyage->transferRetrySeconds > realNow)
    {
        return;
    }
    MapRuntimeResult result;
    result.scope = CaptureMapSessionScope(runtime_.sessions_, id);
    // The move to the pad uses the NPC warp type, the deck exit the landing type.
    const auto spawnType = session->ferryVoyage->registered ? kFerryWaitingSpawnType : kAirshipLandingSpawnType;
    if (!TransferFerryPassenger(result, id, route.originZoneId, route.waiting, spawnType))
    {
        // A refused move leaves the voyage in place for the next tick.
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
    if (session && session->ferryVoyage)
    {
        if (remote)
        {
            session->ferryVoyage->transferRetrySeconds = realNow + 10;
        }
        else
        {
            session->ferryVoyage->moveIssued = true;
            session->ferryVoyage->zoneId     = route.originZoneId;
        }
    }
    runtime_.AppendPendingSessionSends(id, std::move(result.clientSends), result.scope);
    runtime_.QueuePendingBackendSends(id, result);
    runtime_.QueueZoneInSendsForSession(result, id);
}

// The deck after the departure scene, the destination pad after the arrival fade.
void MapRuntimeMovement::CompleteFerryLeg(MapRuntimeResult& result, const std::uint32_t id)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto*                            session = runtime_.sessions_.GetSession(id);
    const auto                       catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetFerryCatalog() : nullptr;
    if (!session || !session->character || !session->ferryVoyage || !catalog)
    {
        return;
    }
    const auto* route = catalog->Route(session->ferryVoyage->routeClassId);
    if (!route)
    {
        session->ferryVoyage.reset();
        return;
    }
    const bool departing = session->ferryVoyage->phase == FerryPhase::Departing;
    const auto zoneId    = departing ? catalog->DeckZoneId() : route->destinationZoneId;
    const auto before    = session->character->position;
    // A zone another map process owns is a request to the world: the voyage stays as it is until
    // the world moves the session, and a refusal retries after a pause.
    const bool         remote  = runtime_.zoneRegistry_.GetZone(zoneId) == nullptr;
    const std::int64_t realNow = static_cast<std::int64_t>(CurrentMillisecondsUtc() / 1000);
    if (remote && session->ferryVoyage->transferRetrySeconds > realNow)
    {
        return;
    }
    if (!TransferFerryPassenger(result, id, zoneId, departing ? route->deck : route->landing, kAirshipLandingSpawnType))
    {
        // A refused boarding leaves the passenger at the dock.
        // A refused landing retries on the next tick.
        session = runtime_.sessions_.GetSession(id);
        if (session && session->character && !session->pendingZoneIn)
        {
            session->character->position             = before;
            session->character->destinationZoneId    = 0;
            session->character->destinationSpawnType = 0;
        }
        if (session && session->ferryVoyage && departing)
        {
            static_cast<void>(DropFerryVoyage(id));
        }
        return;
    }
    session = runtime_.sessions_.GetSession(id);
    if (!session || !session->ferryVoyage)
    {
        return;
    }
    if (remote)
    {
        // The scene is over. Only the transfer is pending,
        // so the receipt must not hold other events.
        session->ferryVoyage->transferRetrySeconds = realNow + 10;
        session->ferryVoyage->scene.reset();
        return;
    }
    if (departing)
    {
        session->ferryVoyage->phase         = FerryPhase::AtSea;
        session->ferryVoyage->zoneId        = zoneId;
        session->ferryVoyage->sameZoneMoves = session->sameZoneMoveCount;
        session->ferryVoyage->scene.reset();
    }
    else
    {
        session->ferryVoyage.reset();
    }
}

void MapRuntimeMovement::ContinueFerryVoyage(MapRuntimeResult& result, const std::uint32_t id)
{
    auto* session = runtime_.sessions_.GetSession(id);
    if (!session || !session->character || !session->ferryVoyage || !session->ferryVoyage->scene ||
        session->ferryVoyage->scene->phase != TransportSceneReceipt::Phase::Complete || runtime_.outerGenericVars_)
    {
        return;
    }
    if (session->currentEventOwner != 0)
    {
        if (!SceneEventIsOpen(*session, *session->ferryVoyage->scene))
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
    CompleteFerryLeg(result, id);
}

bool MapRuntimeMovement::DropFerryVoyage(const std::uint32_t id)
{
    auto* session = runtime_.sessions_.GetSession(id);
    if (!session || !session->ferryVoyage)
    {
        return true;
    }
    // Only the invitation's own event is closed. An unrelated one stays.
    if (session->ferryVoyage->scene && !CloseTransportScene(id, *session, *session->ferryVoyage->scene))
    {
        return false;
    }
    session->ferryVoyage.reset();
    return true;
}

void MapRuntimeMovement::ReplayFerryVisuals(const std::uint32_t id, const std::int64_t nowSeconds)
{
    auto*      session = runtime_.sessions_.GetSession(id);
    const auto catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetFerryCatalog() : nullptr;
    if (!session || !session->character || !catalog || !runtime_.scriptActorLookup_ || session->isLinkDead ||
        !session->zoneInComplete || session->pendingZoneIn)
    {
        return;
    }
    // The spawn hooks already play the current window.
    // Replay a class only when its window changes.
    const std::array<std::uint32_t, 3> classes{ kShipPortActorClassId, kRouteLandOutClassId, kRouteLandInClassId };
    std::vector<std::uint32_t>         replayed;
    for (std::size_t index = 0; index != classes.size(); ++index)
    {
        const auto window = FerryVisualWindow(classes[index], nowSeconds);
        if (session->ferryVisualPhase[index] >= 0 && session->ferryVisualPhase[index] != window)
        {
            replayed.push_back(classes[index]);
        }
        session->ferryVisualPhase[index] = window;
    }
    if (replayed.empty())
    {
        return;
    }
    std::vector<std::uint32_t> animated;
    for (const auto& entry : runtime_.scriptActorLookup_->Entries())
    {
        if (std::find(replayed.begin(), replayed.end(), entry.spawn.actorClassId) != replayed.end() &&
            catalog->IsVisualPlacement(entry.spawn.uniqueId) && entry.spawn.zoneId == session->zoneId &&
            std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), entry.actorId) != session->streamedActorIds.end())
        {
            animated.push_back(entry.actorId);
        }
    }
    if (animated.empty())
    {
        return;
    }
    MapRuntimeResult result;
    result.scope = CaptureMapSessionScope(runtime_.sessions_, id);
    if (runtime_.DispatchActorSpawnHooks(result, *session, animated))
    {
        runtime_.AppendPendingSessionSends(id, std::move(result.clientSends), result.scope);
    }
}

void MapRuntimeMovement::TickFerryDoors(const std::int64_t nowMillis)
{
    const auto catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetFerryCatalog() : nullptr;
    if (!catalog || !catalog->Valid() || catalog->DeckDoors().placements.empty() || !runtime_.scriptActorLookup_)
    {
        return;
    }
    const auto& rule = catalog->DeckDoors();
    // A backward clock step restarts the scan rather than stalling it.
    if (nowMillis < nextFerryDoorScanMillis_ && nextFerryDoorScanMillis_ - nowMillis <= rule.scanIntervalMillis)
    {
        return;
    }
    nextFerryDoorScanMillis_ = nowMillis + rule.scanIntervalMillis;

    std::vector<MapSession*> passengers;
    for (const auto sessionId : runtime_.sessions_.SessionIds())
    {
        auto* session = runtime_.sessions_.GetSession(sessionId);
        if (!session)
        {
            continue;
        }
        if (session->character && session->zoneId == catalog->DeckZoneId() && session->character->currentPrivateArea.value_or("").empty() &&
            session->zoneInComplete && !session->pendingZoneIn && !session->isLinkDead)
        {
            // A zone-in rebuilds the client's actors, so nothing it was told is open any more.
            if (session->ferryOpenDoorsZoneIn != session->zoneInArrivalCount)
            {
                session->ferryOpenDoors.clear();
                session->ferryOpenDoorsZoneIn = session->zoneInArrivalCount;
            }
            passengers.push_back(session);
        }
        else
        {
            session->ferryOpenDoors.clear();
        }
    }
    // An open door keeps its state until its close delay runs out, even with the deck empty.
    if (passengers.empty() && std::none_of(ferryDoors_.begin(), ferryDoors_.end(), [](const FerryDoorState& door)
                                           {
                                               return door.open;
                                           }))
    {
        ferryDoors_.clear();
        return;
    }

    for (const auto& placement : rule.placements)
    {
        const auto* found = runtime_.scriptActorLookup_->FindByUniqueId(placement);
        if (!found || found->spawn.zoneId != catalog->DeckZoneId() || !found->spawn.privateAreaName.empty())
        {
            continue;
        }
        const auto& entry = *found;
        // A door opens for a passenger inside the open radius and holds until none is inside the wider one.
        const double openSquared = rule.openRadius * rule.openRadius;
        const double holdSquared = rule.holdRadius * rule.holdRadius;
        bool         nearOpen    = false;
        bool         nearHold    = false;
        for (const auto* passenger : passengers)
        {
            const auto&  position = passenger->character->position;
            const double dx       = position.x - entry.spawn.position.x;
            const double dz       = position.z - entry.spawn.position.z;
            const double squared  = dx * dx + dz * dz;
            if (std::abs(position.y - entry.spawn.position.y) > rule.verticalTolerance || squared > holdSquared)
            {
                continue;
            }
            nearHold = true;
            if (squared <= openSquared)
            {
                nearOpen = true;
                break;
            }
        }
        auto state = std::find_if(ferryDoors_.begin(), ferryDoors_.end(), [&](const FerryDoorState& door)
                                  {
                                      return door.actorId == entry.actorId;
                                  });
        if (state == ferryDoors_.end())
        {
            FerryDoorState fresh;
            fresh.actorId = entry.actorId;
            ferryDoors_.push_back(fresh);
            state = std::prev(ferryDoors_.end());
        }
        if (nearOpen)
        {
            state->open             = true;
            state->clearSinceMillis = -1;
        }
        else if (!state->open || nearHold)
        {
            state->clearSinceMillis = -1;
        }
        else if (state->clearSinceMillis < 0)
        {
            state->clearSinceMillis = nowMillis;
        }
        else if (nowMillis - state->clearSinceMillis >= rule.closeDelayMillis)
        {
            state->open             = false;
            state->clearSinceMillis = -1;
        }

        // Each client is told the door's state once, and again only when it changes or it respawns.
        for (auto* passenger : passengers)
        {
            const bool streamed = std::find(passenger->streamedActorIds.begin(), passenger->streamedActorIds.end(), entry.actorId) !=
                                  passenger->streamedActorIds.end();
            auto&      told     = passenger->ferryOpenDoors;
            const auto marked   = std::find(told.begin(), told.end(), entry.actorId);
            if (!streamed)
            {
                if (marked != told.end())
                {
                    told.erase(marked);
                }
                continue;
            }
            if (state->open == (marked != told.end()))
            {
                continue;
            }
            if (state->open)
            {
                told.push_back(entry.actorId);
            }
            else
            {
                told.erase(marked);
            }
            if (auto packet = protocol::map::BuildPlayBGAnimationPacket(entry.actorId, state->open ? "open" : "clos"))
            {
                std::vector<protocol::SubPacket> sends;
                sends.push_back(std::move(*packet));
                runtime_.AppendPendingSessionSends(passenger->sessionId, std::move(sends));
            }
        }
    }
}

void MapRuntimeMovement::TickFerryVoyage(const std::uint32_t id, const std::int64_t nowUtcMillis)
{
    const std::int64_t now = nowUtcMillis / 1000;
    ReplayFerryVisuals(id, now);
    auto*      session = runtime_.sessions_.GetSession(id);
    const auto catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetFerryCatalog() : nullptr;
    if (!session || !session->character || !catalog || !catalog->Valid())
    {
        return;
    }
    const auto& schedule = catalog->Schedule();
    auto&       voyage   = session->ferryVoyage;
    if (session->isLinkDead || session->guildleveSessionSuspended)
    {
        // A passenger who drops off the dock loses the sailing.
        // One at sea resumes from the schedule.
        if (voyage && voyage->phase != FerryPhase::AtSea && voyage->phase != FerryPhase::Arriving)
        {
            static_cast<void>(DropFerryVoyage(id));
        }
        return;
    }
    if (!session->zoneInComplete || session->pendingZoneIn)
    {
        return;
    }
    const auto flush = [&](MapRuntimeResult& result)
    {
        runtime_.AppendPendingSessionSends(id, std::move(result.clientSends), result.scope);
        runtime_.QueuePendingBackendSends(id, result);
        runtime_.QueueZoneInSendsForSession(result, id);
    };
    const auto land = [&]
    {
        MapRuntimeResult result;
        result.scope = CaptureMapSessionScope(runtime_.sessions_, id);
        CompleteFerryLeg(result, id);
        flush(result);
    };
    // The crossing is rebuilt only from a real zone-in to the deck, never from a cleared voyage.
    const bool freshZoneIn   = session->zoneInArrivalCount != session->ferrySeenZoneIn;
    session->ferrySeenZoneIn = session->zoneInArrivalCount;
    if (!voyage)
    {
        // A relog, restart or remote boarding derives the crossing from the schedule.
        const auto* deckRoute = freshZoneIn && session->zoneId == catalog->DeckZoneId() ? catalog->RouteForDeckSide(session->character->position.z) : nullptr;
        if (!deckRoute)
        {
            return;
        }
        const std::int64_t cycle = schedule.cycleSeconds;
        const std::int64_t age   = ((now - static_cast<std::int64_t>(schedule.departureSecond)) % cycle + cycle) % cycle;
        FerryVoyage        resumed;
        resumed.routeClassId   = deckRoute->attendantActorClassId;
        resumed.phase          = FerryPhase::AtSea;
        resumed.zoneId         = session->zoneId;
        resumed.sameZoneMoves  = session->sameZoneMoveCount;
        resumed.castingOffSent = age >= kFreshSailingSeconds;
        const auto arrival     = CurrentFerryArrival(schedule, now);
        if (arrival && age >= kLateArrivalSeconds)
        {
            resumed.arrivalSeconds = *arrival;
        }
        else
        {
            // The crossing already ended, or this is a late arrival of the sailing before: land at once.
            resumed.phase               = FerryPhase::Arriving;
            resumed.arrivalSeconds      = now;
            resumed.fadeDeadlineSeconds = now;
            resumed.arrivalNoticeSent   = true;
            resumed.castingOffSent      = true;
        }
        voyage = resumed;
    }
    const auto* route = catalog->Route(voyage->routeClassId);
    if (!route || session->zoneId != voyage->zoneId)
    {
        static_cast<void>(DropFerryVoyage(id));
        return;
    }
    const bool atDock = voyage->phase == FerryPhase::Waiting || voyage->phase == FerryPhase::Departing;
    if ((atDock && session->zoneInArrivalCount != voyage->zoneInCount) ||
        (voyage->phase != FerryPhase::Moving && session->sameZoneMoveCount != voyage->sameZoneMoves))
    {
        // Any zone-in after the pad, or an in-zone move at the pad or at sea, is a warp the ferry did not order.
        static_cast<void>(DropFerryVoyage(id));
        return;
    }

    if (voyage->phase == FerryPhase::Moving)
    {
        if (!voyage->moveIssued)
        {
            if (Idle(*session))
            {
                BeginFerryMove(id, *route);
            }
        }
        else if (!voyage->registered)
        {
            voyage.reset();
        }
        else
        {
            voyage->phase         = FerryPhase::Waiting;
            voyage->zoneInCount   = session->zoneInArrivalCount;
            voyage->sameZoneMoves = session->sameZoneMoveCount;
            // The sailing is taken from the pad arrival, so a passenger who loads in inside the
            // cutoff takes the next one.
            if (const auto departure = NextFerryDeparture(schedule, now))
            {
                voyage->departureSeconds = *departure;
            }
        }
        return;
    }

    if (voyage->phase == FerryPhase::Waiting)
    {
        // A GM departure leaves at the first tick that can invite, however long the passenger is busy.
        if (voyage->departNow)
        {
            voyage->departureSeconds = now;
        }
        if (now < voyage->departureSeconds)
        {
            return;
        }
        // A passenger who stays busy through the whole crossing misses the sailing.
        if (now >= voyage->departureSeconds + static_cast<std::int64_t>(schedule.voyageSeconds))
        {
            voyage.reset();
            return;
        }
        const auto* attendant = BoardingAirshipAttendant(*session, voyage->routeClassId);
        if (!attendant || !Idle(*session) || !runtime_.luaRuntime_ || runtime_.luaRuntime_->AirshipSceneDirectorActorId() == 0)
        {
            return;
        }
        const auto receipt = MakeFerryReceipt(*session, attendant->actorId, nowUtcMillis + static_cast<std::int64_t>(schedule.departureSceneTimeoutSeconds) * 1000);
        if (!InviteTransportScene(id, attendant->actorId, receipt))
        {
            return;
        }
        voyage->scene     = receipt;
        voyage->phase     = FerryPhase::Departing;
        voyage->departNow = false;
        // The crossing follows the schedule, so a late boarder arrives with the sailing.
        voyage->arrivalSeconds = voyage->departureSeconds + schedule.voyageSeconds;
        return;
    }

    if (voyage->phase == FerryPhase::Departing)
    {
        if (!voyage->scene)
        {
            // A released scene with a pending transfer retries the boarding.
            // Otherwise the sailing is lost.
            if (voyage->transferRetrySeconds != 0)
            {
                land();
            }
            else
            {
                voyage.reset();
            }
            return;
        }
        if (voyage->scene->phase == TransportSceneReceipt::Phase::Complete)
        {
            MapRuntimeResult result;
            result.scope = CaptureMapSessionScope(runtime_.sessions_, id);
            ContinueFerryVoyage(result, id);
            flush(result);
            return;
        }
        // A stalled scene leaves the passenger at the dock.
        if (nowUtcMillis >= voyage->scene->phaseDeadlineUtcMillis && CloseTransportScene(id, *session, *voyage->scene))
        {
            voyage.reset();
        }
        return;
    }

    if (voyage->phase == FerryPhase::AtSea)
    {
        if (!voyage->castingOffSent)
        {
            voyage->castingOffSent = AnnounceFerryText(id, *catalog, *route, catalog->Text().castingOff);
        }
        if (!voyage->arrivalNoticeSent && now >= voyage->arrivalSeconds - static_cast<std::int64_t>(schedule.arrivalNoticeSeconds))
        {
            voyage->arrivalNoticeSent = AnnounceFerryText(id, *catalog, *route, route->arrivalTextId);
        }
        if (now < voyage->arrivalSeconds)
        {
            return;
        }
        voyage->phase               = FerryPhase::Arriving;
        voyage->fadeDeadlineSeconds = now + schedule.arrivalFadeTimeoutSeconds;
    }

    if (voyage->phase != FerryPhase::Arriving)
    {
        return;
    }
    if (voyage->scene && voyage->scene->phase == TransportSceneReceipt::Phase::Complete)
    {
        MapRuntimeResult result;
        result.scope = CaptureMapSessionScope(runtime_.sessions_, id);
        ContinueFerryVoyage(result, id);
        flush(result);
        return;
    }
    if (voyage->scene)
    {
        // The invitation deadline is the fade admission timeout.
        // Admission moves it to the scene deadline.
        if (nowUtcMillis < voyage->scene->phaseDeadlineUtcMillis || !CloseTransportScene(id, *session, *voyage->scene))
        {
            return;
        }
        voyage->scene.reset();
        land();
        return;
    }
    if (now >= voyage->fadeDeadlineSeconds || voyage->transferRetrySeconds != 0)
    {
        // The passenger lands without the fade, but never over an unrelated event: wait for it.
        if (Idle(*session))
        {
            land();
        }
        return;
    }
    if (!Idle(*session) || !runtime_.luaRuntime_ || runtime_.luaRuntime_->AirshipSceneDirectorActorId() == 0)
    {
        return;
    }
    const auto* steersman = DeckSteersman(*session, *catalog, *route);
    if (!steersman || !BoardingAirshipAttendant(*session, catalog->SteersmanActorClassId(), steersman->actorId))
    {
        return;
    }
    const auto receipt = MakeFerryReceipt(*session, steersman->actorId, nowUtcMillis + static_cast<std::int64_t>(schedule.arrivalFadeTimeoutSeconds) * 1000);
    if (InviteTransportScene(id, steersman->actorId, receipt))
    {
        voyage->scene = receipt;
    }
}

bool MapRuntimeMovement::HandleFerryEventStart(MapRuntimeResult& result, MapSession& session)
{
    if (!session.ferryVoyage || !session.ferryVoyage->scene || session.ferryVoyage->scene->phase == TransportSceneReceipt::Phase::Waiting)
    {
        return false;
    }
    auto& voyage  = *session.ferryVoyage;
    auto& receipt = *voyage.scene;
    if (receipt.registrationGeneration != session.registrationGeneration ||
        receipt.worldRegistrationGeneration != session.worldRegistrationGeneration || receipt.characterId != session.ActorId())
    {
        voyage.scene.reset();
        return false;
    }
    // Only the scene's own event is the ferry's business. Any other start passes through.
    if (session.currentEventOwner != receipt.attendantActorId || session.currentEventName != receipt.eventName)
    {
        return false;
    }
    const auto catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetFerryCatalog() : nullptr;
    const auto route   = catalog ? catalog->Route(voyage.routeClassId) : nullptr;
    const bool pending = session.currentEventType == kFerryPendingNoticeType;
    if (AdmitTransportSceneStart(result, session, receipt))
    {
        // Admission of the arrival fade ends its short timeout: the scene deadline applies from here.
        if (pending && catalog && receipt.phase == TransportSceneReceipt::Phase::Invited && voyage.phase == FerryPhase::Arriving)
        {
            receipt.phaseDeadlineUtcMillis = static_cast<std::int64_t>(CurrentMillisecondsUtc()) + static_cast<std::int64_t>(catalog->Schedule().departureSceneTimeoutSeconds) * 1000;
        }
        return true;
    }
    if (receipt.phase != TransportSceneReceipt::Phase::Invited || !route)
    {
        return true;
    }
    const auto& schedule = catalog->Schedule();
    if (voyage.phase == FerryPhase::Departing)
    {
        if (BoardingAirshipAttendant(session, voyage.routeClassId, receipt.attendantActorId))
        {
            DelegateTransportScene(result, session, receipt, "eventDeparture", { route->departureScene }, static_cast<std::int64_t>(schedule.departureSceneTimeoutSeconds) * 1000);
        }
    }
    else if (voyage.phase == FerryPhase::Arriving && BoardingAirshipAttendant(session, catalog->SteersmanActorClassId(), receipt.attendantActorId))
    {
        DelegateTransportScene(result, session, receipt, "processAfterWarpFadeOutGeneral", {}, static_cast<std::int64_t>(schedule.departureSceneTimeoutSeconds) * 1000);
    }
    return true;
}

bool MapRuntimeMovement::HandleFerryEventUpdate(MapRuntimeResult& result, MapSession& session)
{
    if (!session.ferryVoyage || !session.ferryVoyage->scene || session.ferryVoyage->scene->phase == TransportSceneReceipt::Phase::Waiting)
    {
        return false;
    }
    const auto& voyage  = *session.ferryVoyage;
    auto&       receipt = *session.ferryVoyage->scene;
    if (session.currentEventOwner != receipt.attendantActorId || session.currentEventName != receipt.eventName)
    {
        return false;
    }
    // Only the void return of the scene call (unknown1 0, one nil param) ends it. The departure also
    // needs its play and result notices first. The arrival fade has none. Any other update keeps
    // the event open until the deadline.
    const bool armed = voyage.phase == FerryPhase::Departing ? receipt.sceneIndex == 1 : voyage.phase == FerryPhase::Arriving;
    if (receipt.phase == TransportSceneReceipt::Phase::Playing && armed && session.lastEventUpdateUnknown1 == 0 && SceneEventIsOpen(session, receipt))
    {
        const auto reply = DecodeLuaParams(session.lastEventUpdateLuaParams);
        if (reply.Succeeded() && reply.arguments.size() == 1 && reply.arguments.front().type == MapLuaRuntimeActionArgumentType::Nil)
        {
            receipt.phase = TransportSceneReceipt::Phase::Complete;
            ContinueFerryVoyage(result, session.sessionId);
        }
    }
    return true;
}

void MapRuntimeMovement::ConsumeFerrySceneNotice(const std::uint32_t id, const MapSceneNotice& notice)
{
    auto* session = runtime_.sessions_.GetSession(id);
    if (!session || !session->character || !session->ferryVoyage || !session->ferryVoyage->scene)
    {
        return;
    }
    auto&      voyage  = *session->ferryVoyage;
    auto&      receipt = *voyage.scene;
    const auto catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetFerryCatalog() : nullptr;
    const auto route   = catalog ? catalog->Route(voyage.routeClassId) : nullptr;
    // The arrival fade plays no scene, so only the departure consumes notices, and it has one scene.
    if (!route || voyage.phase != FerryPhase::Departing || receipt.phase != TransportSceneReceipt::Phase::Playing ||
        receipt.characterId != session->ActorId() || receipt.registrationGeneration != session->registrationGeneration ||
        receipt.worldRegistrationGeneration != session->worldRegistrationGeneration ||
        receipt.sceneIndex != 0 || notice.operands.size() != 0x28 || notice.registrationGeneration != receipt.registrationGeneration ||
        notice.serial <= receipt.lastNoticeSerial || notice.eventOwner != receipt.attendantActorId ||
        notice.eventName != receipt.eventName || notice.eventType != receipt.eventType || !SceneEventIsOpen(*session, receipt) ||
        !BoardingAirshipAttendant(*session, voyage.routeClassId, receipt.attendantActorId))
    {
        return;
    }
    AdvanceTransportScene(receipt, notice, route->departureScene, static_cast<std::int64_t>(catalog->Schedule().departureSceneTimeoutSeconds) * 1000);
}

MapLuaAirshipResult MapRuntimeMovement::RunFerryCommand(
    const std::uint32_t         sessionId,
    const std::uint64_t         generation,
    const std::uint64_t         worldGeneration,
    const std::uint32_t         characterId,
    const std::uint32_t         eventOwner,
    const MapLuaAirshipRequest& request)
{
    MapLuaAirshipResult outcome;
    auto*               session = runtime_.sessions_.GetSession(sessionId);
    const auto          catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetFerryCatalog() : nullptr;
    if (!session || !session->character || session->registrationGeneration != generation ||
        session->worldRegistrationGeneration != worldGeneration || session->ActorId() != characterId ||
        request.characterId != characterId || session->currentEventOwner != eventOwner || !catalog || !catalog->Valid())
    {
        return outcome;
    }
    const std::string_view operation = std::string_view(request.operation).substr(kFerryCommandPrefix.size());
    auto&                  voyage    = session->ferryVoyage;
    // "depart" is the GM form of "register": the passenger sails from the first tick at the pad.
    const bool departNow = operation == "depart";
    if (operation == "register" || departNow)
    {
        const auto* route = catalog->Route(request.attendantClassId);
        if (!route)
        {
            return outcome;
        }
        if (voyage)
        {
            // Talking again while registered only reports the sailing.
            // A GM departure still applies.
            if (voyage->registered && departNow && (voyage->phase == FerryPhase::Moving || voyage->phase == FerryPhase::Waiting))
            {
                voyage->departNow = true;
                outcome.status    = "departing";
            }
            else if (voyage->registered && (voyage->phase == FerryPhase::Moving || voyage->phase == FerryPhase::Waiting || voyage->phase == FerryPhase::Departing))
            {
                outcome.status    = "waiting";
                outcome.departure = voyage->departureSeconds;
            }
            return outcome;
        }
        const auto& character = *session->character;
        if (session->zoneId != route->originZoneId || !session->zoneInComplete || session->pendingZoneIn || session->isLinkDead ||
            session->guildleveSessionSuspended || character.jailOrigin || character.currentContentInstanceId != 0 || character.contentReturn ||
            character.destinationZoneId != 0 || character.currentZoneId != session->zoneId || character.currentPrivateArea.has_value())
        {
            return outcome;
        }
        const auto departure = NextFerryDeparture(catalog->Schedule(), static_cast<std::int64_t>(CurrentMillisecondsUtc() / 1000));
        if (!departure)
        {
            return outcome;
        }
        FerryVoyage registered;
        registered.routeClassId     = route->attendantActorClassId;
        registered.zoneId           = session->zoneId;
        registered.departureSeconds = *departure;
        registered.departNow        = departNow;
        voyage                      = registered;
        outcome.status              = departNow ? "departing" : "registered";
        outcome.departure           = departNow ? 0 : *departure;
    }
    else if (operation == "cancel")
    {
        if (!voyage)
        {
            outcome.status = "none";
        }
        else if (voyage->phase == FerryPhase::Moving || voyage->phase == FerryPhase::Waiting)
        {
            voyage.reset();
            outcome.status = "cancelled";
        }
    }
    else if (operation == "leave")
    {
        // The deck exit door sends a passenger to the dock of the ship's origin without a
        // registration, at sea or in the arrival window.
        const auto* side = session->zoneId == catalog->DeckZoneId() ? catalog->RouteForDeckSide(session->character->position.z) : nullptr;
        // A deck passenger whose voyage was cleared leaves by the ship they stand on.
        const bool stranded = side && !voyage;
        if (stranded)
        {
            FerryVoyage fresh;
            fresh.routeClassId = side->attendantActorClassId;
            fresh.zoneId       = session->zoneId;
            voyage             = fresh;
        }
        // A playing fade or a landing already requested from another map process is past recall.
        const bool landing = voyage && !stranded && voyage->phase == FerryPhase::Arriving &&
                             ((voyage->scene && voyage->scene->phase != TransportSceneReceipt::Phase::Invited) || voyage->transferRetrySeconds != 0);
        if (side && !landing && (stranded || voyage->phase == FerryPhase::AtSea || voyage->phase == FerryPhase::Arriving))
        {
            // An invited arrival fade is withdrawn. The door's own event stays open.
            if (voyage->scene && !CloseTransportScene(sessionId, *session, *voyage->scene))
            {
                return outcome;
            }
            voyage->scene.reset();
            voyage->phase                = FerryPhase::Moving;
            voyage->registered           = false;
            voyage->moveIssued           = false;
            voyage->transferRetrySeconds = 0;
            outcome.status               = "left";
        }
    }
    return outcome;
}

} // namespace bahamut::map
