#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kItemSearchPurchaseRequestPayloadSize = 0x40;

// The quantity to buy and the echoed fields of the chosen price row.
struct ItemSearchPurchaseRequest
{
    std::uint64_t listingId       = 0; // row +0x00
    std::uint32_t itemId          = 0;
    std::uint32_t districtIndex   = 0;
    std::int32_t  price           = 0; // whole listing
    std::int32_t  listingQuantity = 0;
    std::uint32_t quantity        = 0;
    bool          setSale         = false;
    std::uint8_t  quality         = 0;
};

// The echoed row +0x1A and seller name are not read.
// xivl-decomp:docs/net/item-search-exchange.md#direct-purchase-0x01de-request
[[nodiscard]] std::optional<ItemSearchPurchaseRequest> ParseItemSearchPurchaseRequestPacket(const SubPacket& packet);

} // namespace bahamut::protocol::map
