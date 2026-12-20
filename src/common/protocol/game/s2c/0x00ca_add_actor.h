#pragma once

#include "protocol/game/s2c/packet_defaults.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildAddActorPacket(
    std::uint32_t sourceActorId,
    std::uint8_t  value,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
