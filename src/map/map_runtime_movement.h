#pragma once

#include "approach_doors.h"

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "actor/script/script_actor_lookup.h"
#include "ipc/ipc_envelope.h"
#include "ipc_structs.h"
#include "lua/lua_runtime.h"
#include "map_runtime_results.h"
#include "navigation/navmesh_provider.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "session/event_state.h"
#include "session/session_types.h"
#include "session/travel_state.h"
#include "transports/airship.h"
#include "transports/airship_persistence.h"
#include "transports/ferry.h"
#include "zone/same_zone_move.h"
#include "zone/seamless_boundary.h"
#include "zone/zone_definition.h"
#include "zone/zone_in_dispatch.h"
#include "zone/zone_line.h"
#include "zone/zone_private_area.h"
#include "zone/zone_runtime_state_registry.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bahamut::map
{

class MapRuntime;
class MapRuntimeInventory;
struct MapPacketProcessorEvent;
struct MapRuntimeAirshipTestAccess;
struct MapSession;

// Zone-change requests, position persistence, seamless crossings, airship
// travel and zone-line state. It reaches the session store and the shared send
// helpers through the owning MapRuntime.
class MapRuntimeMovement final
{
public:
    explicit MapRuntimeMovement(MapRuntime& runtime)
    : runtime_(runtime)
    {
    }

    MapRuntimeMovement(const MapRuntimeMovement&)            = delete;
    MapRuntimeMovement& operator=(const MapRuntimeMovement&) = delete;

    [[nodiscard]] AirshipQuoteResult QuoteAirship(
        const CharacterCore& character,
        std::uint32_t        attendantActorClassId,
        std::uint8_t         destinationChoice,
        bool                 routeTicketAvailable) const;
    [[nodiscard]] AirshipRepositoryResult BookAirship(std::uint32_t sessionId, const AirshipQuote& quote, std::int64_t nowUtcMillis);
    [[nodiscard]] AirshipRepositoryResult CancelAirshipBeforeTravel(std::uint32_t      sessionId,
                                                                    AirshipOperationId bookingId,
                                                                    std::uint64_t      expectedVersion,
                                                                    std::int64_t       nowUtcMillis);
    [[nodiscard]] AirshipRepositoryResult TryRefundAirship(std::uint32_t sessionId, std::int64_t nowUtcMillis);
    [[nodiscard]] AirshipRepositoryResult EnsureAirshipRecovered(std::uint32_t sessionId);
    // Advances one session's ferry crossing and visuals. The event tick calls it once a second.
    // The clock is a parameter so callers can drive a schedule.
    void TickFerryVoyage(std::uint32_t sessionId, std::int64_t nowUtcMillis);
    // Swings approach doors open for players near them and shut again. The event tick calls it on
    // every poll and it scans on its own interval. The clock only needs to be monotonic.
    void TickApproachDoors(std::int64_t nowMillis);
    // The spawn definitions changed, so the door table is resolved again on the next tick.
    void                                           InvalidateApproachDoors();
    [[nodiscard]] const NavmeshProviderLookup&     Navmeshes() const;
    [[nodiscard]] std::optional<CharacterPosition> SnapToGround(
        std::uint32_t            zoneId,
        const CharacterPosition& position) const;

    void SetSeamlessBoundaryRegistry(const SeamlessBoundaryRegistry& seamlessBoundaryRegistry);

    void SetZoneLineRegistry(const ZoneLineRegistry& zoneLineRegistry);

    [[nodiscard]] bahamut::ipc::WorldRequestZoneChange CreateZoneChangeRequest(
        std::uint32_t sessionId, const bahamut::ipc::ZoneTransferDestination& destination, const bahamut::ipc::AirshipTransferContext& airshipTransfer = {});
    [[nodiscard]] bool PublishZoneChangeRequest(const bahamut::ipc::WorldRequestZoneChange& request);
    void               DiscardQueuedZoneChangeRequest(const bahamut::ipc::WorldRequestZoneChange& request);
    [[nodiscard]] bool OwnsSessionBeginConfirm(const bahamut::ipc::SessionBeginConfirm& confirm) const;
    [[nodiscard]] bool IsFreshAirshipSessionEnd(const bahamut::ipc::SessionEnd& message) const;
    [[nodiscard]] bool HasPendingFreshAirshipPublication(std::uint32_t sessionId) const;

    // Outstanding sent owners and unknown incoming admissions also hold preparation.
    // Covers tick buckets and results held by an open QueuedZoneRequestScope.
    [[nodiscard]] bool HasQueuedZoneRequest(std::uint32_t sessionId, std::uint64_t registrationGeneration, const bahamut::ipc::ZoneRequestId& ignoredIncoming = {}, const bahamut::ipc::WorldRequestZoneChange* ignoredSent = nullptr) const;

    // Restores the character fields a rejected cross-map zone request staged and
    // returns the client to its origin with a same-zone move.
    [[nodiscard]] MapRuntimeResult       ProcessWorldError(const bahamut::ipc::WorldError& message);
    [[nodiscard]] bahamut::ipc::IpcScope CaptureZoneRequestResultScope(const bahamut::ipc::WorldError& message) const;

    [[nodiscard]] SameZoneMoveRuntimeResult MovePlayerWithinZone(
        std::uint32_t     sessionId,
        CharacterPosition position,
        std::uint16_t     spawnType = kSameZoneMoveDefaultSpawnType);
    [[nodiscard]] bool ChangePlayerZone(
        MapRuntimeResult&                 result,
        std::uint32_t                     sessionId,
        std::uint32_t                     zoneId,
        CharacterPosition                 position,
        std::uint16_t                     spawnType,
        const std::optional<std::string>& privateArea,
        std::uint32_t                     paLevel);

    [[nodiscard]] EventRuntimeResult SetActorSpeed(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        float         stopSpeed   = protocol::map::kSetActorSpeedDefaultStop,
        float         walkSpeed   = protocol::map::kSetActorSpeedDefaultWalk,
        float         runSpeed    = protocol::map::kSetActorSpeedDefaultRun,
        float         activeSpeed = protocol::map::kSetActorSpeedDefaultActive);
    // Optional absolute input uses the 0-255 settings scale; empty restores the configured mode.
    [[nodiscard]] EventRuntimeResult SetPlayerMovementSpeed(
        std::uint32_t        sessionId,
        std::uint32_t        actorId,
        std::optional<float> speed);
    [[nodiscard]] EventRuntimeResult SetPlayerSpeedMultiplier(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        float         multiplier);

    // Persists one latest position snapshot per character. A failed snapshot
    // remains dirty for the next tick or shutdown retry, including after the
    // owning session has ended.
    [[nodiscard]] MapPositionFlushResult FlushDirtyPositions();

    // A character saved inside a seam box of the neighbouring zone logs into the zone that owns the point.
    void NormalizeLoginSeamZone(MapSession& session);

private:
    friend class MapRuntime;
    friend class MapRuntimeInventory;
    friend struct MapRuntimeAirshipTestAccess;
    friend struct MapRuntimeFerryTestAccess;

    AirshipRepositoryResult            FinishAirshipSave(std::uint32_t sessionId, AirshipRepositoryResult result);
    [[nodiscard]] MapLuaAirshipHandler MakeAirshipHandlerForSession(
        MapRuntimeResult& result, const MapSession& source, std::uint32_t eventOwner);
    [[nodiscard]] const ScriptActorLookupEntry* BoardingAirshipAttendant(
        const MapSession& session, std::uint32_t actorClassId, std::uint32_t actorId = 0) const;
    void               TickAirshipJourney(std::uint32_t sessionId, std::int64_t nowUtcMillis);
    void               BeginAirshipBoardingMove(std::uint32_t sessionId);
    [[nodiscard]] bool HandleAirshipEventStart(MapRuntimeResult& result, MapSession& session);
    void               ConsumeAirshipSceneNotice(std::uint32_t sessionId, const MapSceneNotice& notice);
    void               ContinueAirshipJourney(MapRuntimeResult& result, std::uint32_t sessionId, std::int64_t nowUtcMillis);
    // The notice-kick scene protocol shared by the airship and ferry crossings.
    [[nodiscard]] bool InviteTransportScene(std::uint32_t sessionId, std::uint32_t attendantActorId, const TransportSceneReceipt& receipt);
    [[nodiscard]] bool CloseTransportScene(std::uint32_t sessionId, MapSession& session, const TransportSceneReceipt& receipt);
    [[nodiscard]] bool AdmitTransportSceneStart(MapRuntimeResult& result, MapSession& session, const TransportSceneReceipt& receipt);
    void               DelegateTransportScene(
        MapRuntimeResult&                       result,
        MapSession&                             session,
        TransportSceneReceipt&                  receipt,
        std::string_view                        function,
        std::initializer_list<std::string_view> scenes,
        std::int64_t                            timeoutMillis);
    static void AdvanceTransportScene(TransportSceneReceipt& receipt, const MapSceneNotice& notice, std::string_view expectedScene, std::int64_t timeoutMillis);

    [[nodiscard]] MapLuaAirshipResult RunFerryCommand(
        std::uint32_t sessionId, std::uint64_t generation, std::uint64_t worldGeneration, std::uint32_t characterId, std::uint32_t eventOwner, const MapLuaAirshipRequest& request);
    [[nodiscard]] bool HandleFerryEventStart(MapRuntimeResult& result, MapSession& session);
    [[nodiscard]] bool HandleFerryEventUpdate(MapRuntimeResult& result, MapSession& session);
    void               ConsumeFerrySceneNotice(std::uint32_t sessionId, const MapSceneNotice& notice);
    void               ContinueFerryVoyage(MapRuntimeResult& result, std::uint32_t sessionId);
    void               CompleteFerryLeg(MapRuntimeResult& result, std::uint32_t sessionId);
    void               BeginFerryMove(std::uint32_t sessionId, const FerryRoute& route);
    void               ReplayFerryVisuals(std::uint32_t sessionId, std::int64_t nowSeconds);
    // Closes the ferry event the receipt owns, then drops the voyage. False when the close failed.
    [[nodiscard]] bool DropFerryVoyage(std::uint32_t sessionId);
    [[nodiscard]] bool TransferFerryPassenger(
        MapRuntimeResult& result, std::uint32_t sessionId, std::uint32_t zoneId, const CharacterPosition& position, std::uint8_t spawnType);
    [[nodiscard]] bool                          AnnounceFerryText(std::uint32_t sessionId, const FerryCatalog& catalog, const FerryRoute& route, std::uint16_t textId);
    [[nodiscard]] const ScriptActorLookupEntry* DeckSteersman(
        const MapSession& session, const FerryCatalog& catalog, const FerryRoute& route) const;
    // Refused: this dispatch did not accept the arrival; the caller reports a
    // save failure. AcceptedReplanned: the arrival is saved and applied, but
    // the saved placement differs from the landing the dispatch plan was built
    // for, so the caller must plan the zone-in again from the applied placement.
    enum class AirshipLandingResult
    {
        Refused,
        Accepted,
        AcceptedReplanned
    };
    [[nodiscard]] AirshipLandingResult AcceptAirshipLanding(std::uint32_t sessionId, std::uint32_t zoneId);
    void                               RejectAirshipTransfer(const bahamut::ipc::WorldError& message);
    void                               ReconcileAirshipTravelTransaction(std::uint32_t sessionId);
    [[nodiscard]] MapRuntimeResult     RecoverFreshAirshipLogin(std::uint32_t sessionId);
    [[nodiscard]] bool                 OwnsFreshAirshipReload(const MapSession& session) const;
    [[nodiscard]] bool                 AirshipPositionFenced(std::uint32_t characterId) const;
    void                               InstallAirshipPositionFence(
        std::uint32_t                               characterId,
        std::uint64_t                               registrationGeneration,
        const bahamut::ipc::AirshipTransferContext& owner);
    void ReleaseAirshipPositionFence(std::uint32_t characterId, std::uint64_t registrationGeneration);

    [[nodiscard]] bool        AirshipTravelHeld(const MapSession& session) const;
    [[nodiscard]] MapSession* AirshipTravelOwner(
        std::uint32_t                               sessionId,
        std::uint32_t                               characterId,
        std::uint64_t                               registrationGeneration,
        const bahamut::ipc::AirshipTransferContext& context);

    struct PendingPositionPersistence
    {
        std::uint64_t                         registrationGeneration = 0;
        CharacterPosition                     position;
        std::uint32_t                         destinationZoneId    = 0;
        std::uint8_t                          destinationSpawnType = 0;
        std::uint32_t                         currentZoneId        = 0;
        std::optional<std::string>            currentPrivateArea;
        std::uint32_t                         currentPrivateAreaType = 0;
        std::optional<CharacterContentReturn> contentReturn;
        // World's counter, set only by SessionEnd staging; 0 when unknown.
        std::uint64_t worldRegistrationGeneration = 0;
    };

    [[nodiscard]] bool StagePositionPersistence(const MapSession& session);
    [[nodiscard]] bool StagePositionPersistence(
        std::uint32_t        characterId,
        std::uint64_t        registrationGeneration,
        const CharacterCore& character,
        std::uint64_t        worldRegistrationGeneration = 0);
    void ClearPositionPersistence(
        std::uint32_t characterId,
        std::uint64_t registrationGeneration);
    void                              ApplyPositionPersistence(MapSession& session);
    [[nodiscard]] CharacterSaveResult SavePendingPosition(
        std::uint32_t                     characterId,
        const PendingPositionPersistence& pending,
        PositionSaveRouting               routing);
    [[nodiscard]] std::optional<PendingPositionPersistence>
         SnapshotPositionPersistence(std::uint32_t characterId) const;
    void RestorePositionPersistence(
        std::uint32_t                                    characterId,
        const std::optional<PendingPositionPersistence>& snapshot);

    void ComposeZoneNavmeshes();

    void DropQueuedZoneRequests(std::uint32_t sessionId, std::uint64_t registrationGeneration);

    [[nodiscard]] bool ApplyPositionUpdate(
        MapRuntimeResult&              result,
        const MapPacketProcessorEvent& event);

    // Movement opcode 0x00CF reaches other players in-zone, never the mover.
    void BroadcastPlayerMove(const MapSession& session);

    // A fired line dispatches a zone-in, so the caller stops the position pass.
    [[nodiscard]] bool ApplyZoneLineCheck(
        MapRuntimeResult& result,
        MapSession&       session,
        bool&             fired);

    [[nodiscard]] bool ApplySeamlessBoundaryCheck(
        MapRuntimeResult& result,
        MapSession&       session);

    [[nodiscard]] bool ApplySeamlessZoneChange(
        MapRuntimeResult&     result,
        MapSession&           session,
        const ZoneDefinition& destinationZone,
        std::uint32_t         boundaryId);

    // Seamless crossings re-anchor the existing player actor instead of respawning it.
    [[nodiscard]] bool AppendSeamlessResyncBundle(
        MapRuntimeResult& result,
        MapSession&       session);

    [[nodiscard]] bool AppendSeamlessResyncGroupBlock(
        MapRuntimeResult& result,
        MapSession&       session);

    [[nodiscard]] bool ApplyLuaPlayerPosition(
        MapRuntimeResult&          result,
        MapSession&                session,
        const MapLuaRuntimeStatus& status);

    [[nodiscard]] bool ApplyLuaWorldManagerMoveInZone(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerZoneChange(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerJailPlayer(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerPardonPlayer(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerWarpToPublicArea(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerWarpToPrivateArea(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerWarpToAetheryte(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerReleasePlayer(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerWarpToActor(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerMovePlayerToActor(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyLuaWorldManagerContentZoneChange(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool AppendTransferKeepListMassDelete(
        MapRuntimeResult&                  result,
        const ZoneInDispatchRuntimeAction& action,
        std::size_t                        zoneInClientSendBaseOffset);

    struct AirshipPositionFence
    {
        std::uint64_t                        registrationGeneration = 0;
        bahamut::ipc::AirshipTransferContext owner{};
    };

    std::unordered_map<std::uint32_t, AirshipPositionFence> airshipPositionFences_;

    struct ZoneRequestOwner
    {
        bahamut::ipc::WorldRequestZoneChange        request;
        std::optional<MapPendingZoneTransferOrigin> origin;
        bool                                        sent              = false;
        bool                                        freshInitialLogin = false;
        bahamut::ipc::IpcScope                      scope;
    };

    std::vector<ZoneRequestOwner>     zoneRequestOwners_;
    std::unordered_set<std::uint32_t> inFlightSessionBegins_;
    // Exact replay drop survives erased sessions; World generations can legitimately return.
    std::unordered_map<std::uint32_t, std::vector<bahamut::ipc::ZoneRequestId>> droppedIncomingZoneRequests_;

    std::unordered_map<std::uint32_t, PendingPositionPersistence> dirtyPositionSlots_;
    // Retain the latest generation for the process lifetime so a delayed
    // ended-session snapshot cannot replay after a newer slot was acknowledged.
    // Cardinality follows unique connected characters, not position operations.
    std::unordered_map<std::uint32_t, std::uint64_t>
        positionPersistenceRegistrationGenerations_;

    ZoneRuntimeStateRegistry        zoneRuntimeStates_;
    const SeamlessBoundaryRegistry* seamlessBoundaryRegistry_ = nullptr;
    const ZoneLineRegistry*         zoneLineRegistry_         = nullptr;
    // The position path has no entropy or clock source, so the lateral spread
    // of zone-line arrivals is drawn from a fixed-seeded engine.
    std::mt19937_64 zoneLineSpreadEngine_{ 0x9E3779B97F4A7C15ULL };

    // One door's shared state: everyone who has it sees it open or closed together.
    struct ApproachDoorState
    {
        ApproachDoorPlacement placement;
        bool                  open             = false;
        std::int64_t          clearSinceMillis = -1;
    };

    void ResolveApproachDoorStates(const ApproachDoorCatalog& catalog);

    std::vector<ApproachDoorState>                 approachDoors_;
    std::unordered_map<std::uint32_t, std::size_t> approachDoorIndex_;
    bool                                           approachDoorsStale_         = true;
    std::int64_t                                   nextApproachDoorScanMillis_ = 0;

    MapRuntime& runtime_;
};

} // namespace bahamut::map
