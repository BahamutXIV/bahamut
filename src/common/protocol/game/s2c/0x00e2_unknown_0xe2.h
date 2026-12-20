#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildUnknown0xE2Packet(
    std::uint32_t playerActorId,
    std::uint8_t  value,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
