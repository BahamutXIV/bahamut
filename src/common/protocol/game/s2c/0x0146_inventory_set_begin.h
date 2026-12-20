#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildInventorySetBeginPacket(
    std::uint32_t sourceActorId,
    std::uint16_t capacity,
    std::uint16_t packageId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
