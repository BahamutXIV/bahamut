#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kItemSearchRetainerRequestPayloadSize = 0x08;

struct ItemSearchRetainerRequest
{
    std::uint32_t itemId = 0;
};

// The client leaves +0x04..+0x07 unwritten.
// xivl-decomp:docs/net/item-search-exchange.md#0x01d7-request-and-0x01e1-reply
[[nodiscard]] std::optional<ItemSearchRetainerRequest> ParseItemSearchRetainerRequestPacket(const SubPacket& packet);

} // namespace bahamut::protocol::map
