#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetPlayerTitlePacket(
    std::uint32_t sourceActorId,
    std::uint32_t titleId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
