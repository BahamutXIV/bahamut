#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace bahamut::protocol::map
{

// Item search price rows. Row bytes not listed here are sent as zero.
// xivl-decomp:docs/net/item-search-exchange.md#price-view-replies-0x01da-0x01db-0x01dc
inline constexpr std::size_t kRetainerResultBodyPayloadSize  = 0x10;
inline constexpr std::size_t kRetainerResultBodyCountOffset  = 0x0C;
inline constexpr std::size_t kRetainerResultBodyRowStride    = 0x80;
inline constexpr std::size_t kRetainerResultBodyNameCapacity = 0x20;
// The client's row cache holds 20 rows and is not bounds checked.
inline constexpr std::size_t kItemSearchPriceRowLimit = 20;
// Server chunk size. The client appends rows across packets.
inline constexpr std::size_t kItemSearchPriceRowsPerPacket = 7;

struct ItemSearchPriceRow
{
    std::uint64_t listingId     = 0; // not displayed, echoed by a direct purchase
    std::uint32_t itemId        = 0;
    std::uint32_t districtIndex = 0;
    std::int32_t  price         = 0; // whole listing
    std::int32_t  quantity      = 0; // the client divides by it
    bool          setSale       = false;
    std::uint8_t  quality       = 1;
    std::string   sellerName;
};

// nullopt for a row with a quantity below 1.
[[nodiscard]] std::optional<SubPacket> BuildRetainerResultBodyPacket(
    std::uint32_t                       sourceActorId,
    std::span<const ItemSearchPriceRow> rows      = {},
    std::uint32_t                       timestamp = 0);

} // namespace bahamut::protocol::map
