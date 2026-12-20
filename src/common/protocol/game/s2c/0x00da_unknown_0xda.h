#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildUnknown0xDAPacket(
    std::uint32_t sourceActorId,
    std::uint32_t value,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
