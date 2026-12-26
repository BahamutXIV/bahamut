#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildMoveActorToPositionPacket(
    std::uint32_t sourceActorId,
    float         x,
    float         y,
    float         z,
    float         rotation,
    std::uint16_t moveState,
    std::uint32_t timestamp = 0,
    // Height above ground, the y of the second vector: xivl-decomp:docs/actor/retail-movement-attribution.md
    float hoverHeight = 0.0F);

} // namespace bahamut::protocol::map
