#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t   kSetOccupancyGroupPayloadSize = 0x40;
inline constexpr std::uint32_t kSetOccupancyGroupNoLocalName = 0xFFFFFFFFU;
inline constexpr std::uint64_t kSetOccupancyGroupUnoccupied  = 0;

// Names the group occupying `occupiedGroupId`. A zero occupying group clears
// the occupancy. The client reads the occupied group's type from the header
// value at +0x08 and shows a claimed monster by whether the occupying group
// contains the viewing player.
[[nodiscard]] std::optional<SubPacket> BuildSetOccupancyGroupPacket(
    std::uint32_t playerActorId,
    std::uint64_t occupiedGroupId,
    std::uint32_t occupiedGroupType,
    std::uint64_t occupyingGroupId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
