#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetPlayerDreamPacket(
    std::uint32_t sourceActorId,
    std::uint8_t  dreamId,
    std::uint8_t  innId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
