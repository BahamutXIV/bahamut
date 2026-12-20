#pragma once

#include "actor/character_state.h"
#include "ipc_structs.h"
#include "transports/airship.h"

#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::map
{

// A dispatched zone-in bundle still waiting for the client's ZoneInComplete.
// The runtime warns once per dispatch, so a client that never acknowledges
// leaves one line naming where it hung.
struct MapZoneInPendingState
{
    std::uint32_t              zoneId          = 0;
    std::uint32_t              privateAreaType = 0;
    std::uint16_t              spawnType       = 0;
    std::optional<std::string> privateArea;
    // Zero until the tick loop first observes this pending zone-in.
    std::uint64_t dispatchedAtMillis = 0;
    bool          hasDispatchMillis  = false;
    bool          stallWarned        = false;
};

enum class AirshipInventoryStatus
{
    Current,
    OutcomeUnknown,
    CacheResyncRequired,
};

enum class MapAirshipTravelPhase : std::uint8_t
{
    Requested,
    Landing,
    Held,
};

struct MapAirshipTravel
{
    struct RefusalSource
    {
        AirshipPlacement placement;
        std::uint32_t    destinationZoneId           = 0;
        std::uint32_t    sessionZoneId               = 0;
        std::uint64_t    worldRegistrationGeneration = 0;
    };

    bahamut::ipc::AirshipTransferContext context{};
    MapAirshipTravelPhase                phase = MapAirshipTravelPhase::Held;
    AirshipPlacement                     landing;
    std::optional<AirshipTransaction>    transaction;
    bool                                 requestSent = false;
    std::optional<RefusalSource>         refusalSource;
    // Capture before attempting travel. Reload must not recapture a changed owner.
    std::optional<RefusalSource> transactionSource;
};

struct MapSessionPendingReposition
{
    std::uint32_t zoneId          = 0;
    double        sourceX         = 0.000;
    double        sourceY         = 0.000;
    double        sourceZ         = 0.000;
    double        destinationX    = 0.000;
    double        destinationY    = 0.000;
    double        destinationZ    = 0.000;
    std::uint64_t expiresAtMillis = 0;
};

struct MapPendingZoneTransferOrigin
{
    CharacterPosition position;
    std::uint32_t     destinationZoneId    = 0;
    std::uint8_t      destinationSpawnType = 0;
};

} // namespace bahamut::map
