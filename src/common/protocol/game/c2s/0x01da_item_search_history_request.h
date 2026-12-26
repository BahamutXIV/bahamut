#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kItemSearchHistoryRequestPayloadSize = 0x10;

struct ItemSearchHistoryRequest
{
    std::uint32_t city     = 0;
    std::uint32_t itemKind = 0;
    std::uint32_t itemId   = 0;
};

// xivl-decomp:docs/net/item-search-exchange.md#history-0x01da-request-and-0x01dd-reply
[[nodiscard]] std::optional<ItemSearchHistoryRequest> ParseItemSearchHistoryRequestPacket(const SubPacket& packet);

} // namespace bahamut::protocol::map
