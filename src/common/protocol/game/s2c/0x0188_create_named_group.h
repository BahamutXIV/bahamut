#pragma once

#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildCreateNamedGroupPacket(
    std::uint32_t      playerActorId,
    const GroupHeader& group,
    std::uint32_t      timestamp = 0);

} // namespace bahamut::protocol::map
