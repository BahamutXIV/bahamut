#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildSetGroupLayoutIdPacket(
    std::uint32_t    playerActorId,
    std::uint64_t    groupId,
    std::uint32_t    memberActorId,
    std::uint32_t    displayNameId,
    std::uint32_t    layoutId,
    std::uint8_t     onlineState,
    std::string_view memberName,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
