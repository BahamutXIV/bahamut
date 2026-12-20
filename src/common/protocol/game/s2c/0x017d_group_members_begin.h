#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildGroupMembersBeginPacket(
    std::uint32_t playerActorId,
    std::uint32_t locationCode,
    std::uint64_t sequenceId,
    std::uint64_t groupId,
    std::uint32_t memberCount,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
