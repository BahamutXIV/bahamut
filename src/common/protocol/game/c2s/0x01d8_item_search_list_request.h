#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kItemSearchListRequestPayloadSize = 0x18;

struct ItemSearchListRequest
{
    std::uint32_t city          = 0;
    std::uint32_t districtIndex = 0;
    std::uint32_t itemKind      = 0;
    std::uint32_t maximumLevel  = 0;
    std::uint32_t minimumLevel  = 0;
};

// The tail dword is unwritten by the client.
// xivl-decomp:docs/net/item-search-market-districts.md#district-and-kind-lists
[[nodiscard]] std::optional<ItemSearchListRequest> ParseItemSearchListRequestPacket(const SubPacket& packet);

} // namespace bahamut::protocol::map
