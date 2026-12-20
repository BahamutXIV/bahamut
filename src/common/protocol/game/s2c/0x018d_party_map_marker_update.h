#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kPartyMapMarkerMaxCount = 16;

struct PartyMapMarker
{
    std::uint32_t playerId    = 0;
    std::uint32_t unknown     = 0;
    float         x           = 0.000F;
    float         y           = 0.000F;
    float         z           = 0.000F;
    float         orientation = 0.0F;
};

[[nodiscard]] std::optional<SubPacket> BuildPartyMapMarkerUpdatePacket(
    std::uint32_t                   playerActorId,
    std::uint64_t                   groupId,
    std::uint32_t                   groupType,
    std::span<const PartyMapMarker> markers,
    std::uint32_t                   timestamp = 0);

} // namespace bahamut::protocol::map
