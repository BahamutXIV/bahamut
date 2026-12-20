#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetActorStatusPacket(
    std::uint32_t sourceActorId,
    std::uint16_t index,
    std::uint16_t statusCode,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
