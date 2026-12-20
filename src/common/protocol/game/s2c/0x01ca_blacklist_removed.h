#pragma once

#include "protocol/game/s2c/0x01c9_blacklist_added.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildBlacklistRemovedPacket(
    std::uint32_t    sourceActorId,
    bool             isSuccess,
    std::string_view nameToRemove,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
