#pragma once

#include "actor/character_state.h"
#include "transports/airship.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

// Prefix of the ferry operations that player:ferryCommand sends through the transport handler.
inline constexpr std::string_view kFerryCommandPrefix = "ferry:";

struct FerrySchedule
{
    std::uint32_t cycleSeconds                 = 0;
    std::uint32_t departureSecond              = 0;
    std::uint32_t boardingCutoffSeconds        = 0;
    std::uint32_t voyageSeconds                = 0;
    std::uint32_t arrivalNoticeSeconds         = 0;
    std::uint32_t departureSceneTimeoutSeconds = 0;
    std::uint32_t arrivalFadeTimeoutSeconds    = 0;
};

// Row ids of the DftSrt text sheet.
struct FerryTextIds
{
    std::uint16_t castingOff        = 0;
    std::uint16_t arrivingLimsa     = 0;
    std::uint16_t arrivingVesperBay = 0;
};

struct FerryRoute
{
    std::uint32_t     attendantActorClassId = 0;
    std::uint32_t     originZoneId          = 0;
    std::string       departureScene;
    CharacterPosition waiting;
    CharacterPosition deck;
    std::uint32_t     destinationZoneId = 0;
    CharacterPosition landing;
    std::uint16_t     arrivalTextId = 0;
};

// The native coast class identifies its sailing direction, not its animation role.
enum class FerryVisualRole : std::uint8_t
{
    DockPort,
    DepartureCoast,
    ArrivalCoast,
};

struct FerryVisualPlacement
{
    std::string     uniqueId;
    FerryVisualRole role;
};

// Immutable startup projection of scripts/data/ferry.lua. No native route
// values are supplied as fallback data.
class FerryCatalog
{
public:
    FerryCatalog(
        FerrySchedule                     schedule,
        FerryTextIds                      text,
        std::uint32_t                     steersmanActorClassId,
        std::uint32_t                     deckZoneId,
        std::vector<FerryRoute>           routes,
        std::vector<FerryVisualPlacement> visualPlacements = {});

    [[nodiscard]] bool                        Valid() const;
    [[nodiscard]] const FerrySchedule&        Schedule() const noexcept;
    [[nodiscard]] const FerryTextIds&         Text() const noexcept;
    [[nodiscard]] std::uint32_t               SteersmanActorClassId() const noexcept;
    [[nodiscard]] std::uint32_t               DeckZoneId() const noexcept;
    [[nodiscard]] std::span<const FerryRoute> Routes() const noexcept;
    [[nodiscard]] const FerryRoute*           Route(std::uint32_t attendantActorClassId) const;
    // The ship whose deck lies on this side of the deck zone's centre line.
    [[nodiscard]] const FerryRoute* RouteForDeckSide(double z) const;
    // True for the dock ship ports and deck route-land objects the ferry animates.
    [[nodiscard]] bool                           IsVisualPlacement(std::string_view uniqueId) const;
    [[nodiscard]] std::optional<FerryVisualRole> VisualRole(std::string_view uniqueId) const;

private:
    FerrySchedule                     schedule_;
    FerryTextIds                      text_;
    std::uint32_t                     steersmanActorClassId_ = 0;
    std::uint32_t                     deckZoneId_            = 0;
    std::vector<FerryRoute>           routes_;
    std::vector<FerryVisualPlacement> visualPlacements_;
};

// Counts the windows of a visual role since the epoch, using the authored
// 600-second client scheduler cycle (ports: 300, departure: 240, arrival: 360).
[[nodiscard]] std::int64_t FerryVisualWindow(FerryVisualRole role, std::int64_t seconds);

// The first departure a passenger registering at nowSeconds can still board: a
// registration inside the cutoff before a departure takes the one after.
[[nodiscard]] std::optional<std::int64_t> NextFerryDeparture(
    const FerrySchedule& schedule,
    std::int64_t         nowSeconds);

// The arrival of the crossing that is under way at nowSeconds, derived from
// the schedule alone. It is empty once the latest departure has already arrived.
[[nodiscard]] std::optional<std::int64_t> CurrentFerryArrival(
    const FerrySchedule& schedule,
    std::int64_t         nowSeconds);

enum class FerryPhase : std::uint8_t
{
    // A move to the pad is pending or in flight. The voyage waits there once it lands.
    Moving,
    Waiting,
    // The departure scene is invited or playing on the origin attendant.
    Departing,
    AtSea,
    // The arrival fade is invited or playing on a deck steersman.
    Arriving,
};

// Per-session crossing state. It is never persisted: a relog at sea rebuilds it
// from the schedule.
struct FerryVoyage
{
    std::uint32_t routeClassId = 0;
    FerryPhase    phase        = FerryPhase::Moving;
    // False for the move back to the dock from the deck, which boards nothing.
    bool registered = true;
    bool moveIssued = false;
    // The zone the session is expected to stay in. Any other zone clears the voyage.
    std::uint32_t zoneId = 0;
    // The zone-in count at the pad. A later zone-in is a warp the ferry did not order.
    std::size_t zoneInCount = 0;
    // The same-zone move count at the pad. A later move is one the ferry did not order.
    std::size_t sameZoneMoves = 0;
    // A remote transfer awaits the world until this real-clock second.
    std::int64_t transferRetrySeconds = 0;
    std::int64_t departureSeconds     = 0;
    std::int64_t arrivalSeconds       = 0;
    std::int64_t fadeDeadlineSeconds  = 0;
    // A GM departure: the sailing leaves at the first tick at the pad instead of on the schedule.
    bool                                 departNow         = false;
    bool                                 castingOffSent    = false;
    bool                                 arrivalNoticeSent = false;
    std::optional<TransportSceneReceipt> scene;
};

} // namespace bahamut::map
