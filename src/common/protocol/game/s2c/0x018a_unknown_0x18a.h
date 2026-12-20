#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildUnknown0x18APacket(
    std::uint32_t playerActorId,
    std::uint64_t groupId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
