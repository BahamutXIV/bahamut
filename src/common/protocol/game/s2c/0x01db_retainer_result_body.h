#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

// The client reads a row count at 0x0C; zero sends no rows.
// xivl-decomp:docs/net/item-search-exchange.md#price-view-replies-0x01da-0x01db-0x01dc
inline constexpr std::size_t kRetainerResultBodyPayloadSize = 0x10;

[[nodiscard]] std::optional<SubPacket> BuildRetainerResultBodyPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
