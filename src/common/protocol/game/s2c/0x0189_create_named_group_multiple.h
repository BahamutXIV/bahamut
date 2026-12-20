#pragma once

#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kCreateNamedGroupMultipleCapacity = 8;

[[nodiscard]] std::optional<SubPacket> BuildCreateNamedGroupMultiplePacket(
    std::uint32_t                playerActorId,
    std::span<const GroupHeader> groups,
    std::uint32_t                timestamp = 0);

} // namespace bahamut::protocol::map
