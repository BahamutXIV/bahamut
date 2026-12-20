#pragma once

#include "actor/character_state.h"
#include "actor/player_registry.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

struct MapSession;

inline constexpr std::uint16_t kSameZoneMoveDefaultSpawnType = 0x0F;
inline constexpr std::uint8_t  kSameZoneMoveControlValue     = 0x10;
// The stale-sample window is a calibration.
inline constexpr std::uint64_t kSameZoneMoveStaleSampleWindowMillis = 5000;

enum class SameZoneMoveError
{
    None,
    MissingCharacter,
    SessionMismatch,
    CharacterMismatch,
    ZoneMismatch,
    PacketBuildFailed
};

enum class SameZoneMoveApplyError
{
    None,
    FailedPlan,
    MissingCharacter,
    SessionMismatch,
    CharacterMismatch,
    ZoneMismatch,
    PlayerRegistryFailed
};

enum class SameZoneMoveEntryKind
{
    LockUpdates,
    Unknown0xE2Packet,
    SetActorPositionPacket,
    UnlockUpdates,
    SendInstanceUpdate
};

struct SameZoneMoveEntry
{
    SameZoneMoveEntryKind              kind = SameZoneMoveEntryKind::LockUpdates;
    std::optional<protocol::SubPacket> packet;

    [[nodiscard]] bool HasPacket() const;
};

struct SameZoneMovePlan
{
    SameZoneMoveError              error     = SameZoneMoveError::None;
    std::uint32_t                  sessionId = 0;
    std::uint32_t                  actorId   = 0;
    std::uint32_t                  zoneId    = 0;
    std::uint16_t                  spawnType = kSameZoneMoveDefaultSpawnType;
    CharacterPosition              position;
    std::vector<SameZoneMoveEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

struct SameZoneMoveApplyResult
{
    SameZoneMoveApplyError error               = SameZoneMoveApplyError::None;
    PlayerRegistryError    playerRegistryError = PlayerRegistryError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SameZoneMovePlan PlanSameZoneMove(
    const MapSession& session,
    CharacterPosition position,
    std::uint16_t     spawnType = kSameZoneMoveDefaultSpawnType);

[[nodiscard]] SameZoneMoveApplyResult ApplySameZoneMovePlan(
    MapSession&             session,
    const SameZoneMovePlan& plan);

[[nodiscard]] SameZoneMoveApplyResult ApplySameZoneMovePlan(
    MapSession&             session,
    PlayerRegistry&         players,
    const SameZoneMovePlan& plan);

} // namespace bahamut::map
