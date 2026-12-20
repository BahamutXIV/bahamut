#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kFriendlistRemovedPayloadSize = 0x37;

[[nodiscard]] std::optional<SubPacket> BuildFriendlistRemovedPacket(
    std::uint32_t    sourceActorId,
    bool             isSuccess,
    std::string_view nameToRemove,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
