#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kItemSearchPriceRequestPayloadSize = 0x10;

struct ItemSearchPriceRequest
{
    std::uint32_t city     = 0;
    std::uint32_t itemKind = 0;
    std::uint32_t itemId   = 0;
};

// xivl-decomp:docs/net/item-search-exchange.md#price-view-0x01d9-request
[[nodiscard]] std::optional<ItemSearchPriceRequest> ParseItemSearchPriceRequestPacket(const SubPacket& packet);

} // namespace bahamut::protocol::map
