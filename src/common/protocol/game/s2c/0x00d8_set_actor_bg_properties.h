#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetActorBGPropertiesPacket(
    std::uint32_t sourceActorId,
    std::uint32_t value1,
    std::uint32_t value2,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
