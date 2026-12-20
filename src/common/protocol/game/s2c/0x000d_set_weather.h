#pragma once

#include "data/enums/weather.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

// Client reads u16 weather at offset 0 and u8 transition at offset 2.
[[nodiscard]] std::optional<SubPacket> BuildSetWeatherPacket(
    std::uint32_t sourceActorId,
    std::uint32_t weatherId,
    std::uint32_t transitionTime,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
