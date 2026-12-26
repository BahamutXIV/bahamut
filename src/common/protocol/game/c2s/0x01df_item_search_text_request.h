#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kItemSearchTextRequestPayloadSize = 0x118;

struct ItemSearchTextRequest
{
    std::uint32_t city = 0;
    // Bytes up to the first NUL of the 256-byte field.
    std::string text;
};

// xivl-decomp:docs/net/item-search-exchange.md#0x01df-payload
[[nodiscard]] std::optional<ItemSearchTextRequest> ParseItemSearchTextRequestPacket(const SubPacket& packet);

} // namespace bahamut::protocol::map
