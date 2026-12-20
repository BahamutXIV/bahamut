#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildUnknown0x132Packet(
    std::uint32_t    sourceActorId,
    std::uint16_t    number,
    std::string_view function,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
