#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildRemoveActorPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp = 0);

// Retail's body is eight zero bytes in every 1.23b capture; the client deletes
// the header's source actor.
[[nodiscard]] std::optional<SubPacket> BuildRemoveActorRetailPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
