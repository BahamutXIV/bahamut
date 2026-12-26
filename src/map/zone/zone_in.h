#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "actor/player_speed_profile.h"
#include "zone/zone_registry.h"

namespace bahamut::map
{

struct MapSession;

inline constexpr std::uint16_t kLoginZoneInSpawnType = 0x1;

// The 0x00E2 body values the client accepts before SetMap: a plain transfer
// fade, and the wipe-and-reload fade a content transfer uses.
inline constexpr std::uint32_t kTransferZoneChangeState        = 0x2;
inline constexpr std::uint32_t kContentTransferZoneChangeState = 0x10;

enum class ZoneInKind
{
    Login,
    Transfer,
    ContentTransfer
};

enum class ZoneInError
{
    None,
    MissingCharacter,
    MissingZone
};

enum class ZoneAreaKind
{
    PublicZone,
    PrivateArea
};

enum class ZoneInApplyError
{
    None,
    FailedPlan,
    SessionMismatch,
    MissingCharacter
};

struct ZoneInPlan
{
    ZoneInKind    kind        = ZoneInKind::Login;
    ZoneInError   error       = ZoneInError::None;
    ZoneAreaKind  areaKind    = ZoneAreaKind::PublicZone;
    std::uint32_t sessionId   = 0;
    std::uint32_t characterId = 0;
    std::uint32_t zoneId      = 0;
    std::uint16_t spawnType   = 0;
    // The 0x00E2 body value this arrival sends. The wipe-and-reload recipe
    // overrides it.
    std::uint32_t zoneChangeState      = kTransferZoneChangeState;
    std::uint32_t loginDirectorActorId = 0;
    std::uint8_t  loginDreamCode       = 0;
    // A login director created for another zone cannot be projected here, so the
    // plan drops it and records it for the runtime to name in one warning.
    std::uint32_t      droppedLoginDirectorActorId = 0;
    std::uint32_t      droppedLoginDirectorZoneId  = 0;
    std::uint32_t      privateAreaType             = 0;
    PlayerSpeedProfile speedProfile;
    float              speedMultiplier = 1.0F;
    std::uint32_t      netStatus       = 0;
    // True when the client already holds the destination's geometry: the current
    // zone, or the zone a transfer goes straight back to. It requires the
    // wipe-and-reload recipe, not a plain transfer.
    bool                       residentGeometry = false;
    std::optional<std::string> privateArea;
    std::string                zoneName;
    std::string                zoneClassPath;

    [[nodiscard]] bool Succeeded() const;
};

struct ZoneInApplyResult
{
    ZoneInApplyError error = ZoneInApplyError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ZoneInPlan PlanLoginZoneIn(const MapSession& session, const ZoneRegistry& zoneRegistry);
[[nodiscard]] ZoneInPlan PlanTransferZoneIn(const MapSession& session, const ZoneRegistry& zoneRegistry);
[[nodiscard]] ZoneInPlan PlanContentTransferZoneIn(
    const MapSession&   session,
    const ZoneRegistry& zoneRegistry);

[[nodiscard]] ZoneInPlan PlanZoneIn(
    const MapSession&   session,
    const ZoneRegistry& zoneRegistry,
    ZoneInKind          kind,
    std::uint16_t       spawnType);

[[nodiscard]] ZoneInApplyResult ApplyZoneInPlan(MapSession& session, const ZoneInPlan& plan);

} // namespace bahamut::map
