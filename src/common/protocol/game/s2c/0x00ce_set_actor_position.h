#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

// Moves at once with no loading screen or fade. The client treats it as
// PlayerWake for the local player when the zoning flag is set:
// xivl-decomp:docs/actor/zone-arrival-and-loading-release.md#type-table
inline constexpr std::uint16_t kSetActorPositionSpawnTypeImmediate  = 0;
inline constexpr std::uint16_t kSetActorPositionSpawnTypePlayerWake = 1;
inline constexpr std::uint16_t kSetActorPositionSpawnTypeWarpDuty   = 2;
inline constexpr std::uint16_t kSetActorPositionSpawnTypeWarp2      = 3;
inline constexpr std::uint16_t kSetActorPositionSpawnTypeWarp3      = 4;
inline constexpr std::uint16_t kSetActorPositionSpawnTypeWarpYellow = 5;
inline constexpr std::uint16_t kSetActorPositionSpawnTypeWarpDuty2  = 6;
inline constexpr std::uint16_t kSetActorPositionSpawnTypeWarpLight  = 7;
// The arrival type zone lines and entrances use.
inline constexpr std::uint16_t kSetActorPositionSpawnTypeZoneDefault = 15;

[[nodiscard]] std::optional<SubPacket> BuildSetActorPositionPacket(
    std::uint32_t sourceActorId,
    std::uint32_t actorId,
    float         x,
    float         y,
    float         z,
    float         rotation,
    std::uint16_t spawnType,
    bool          isZoningPlayer,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
