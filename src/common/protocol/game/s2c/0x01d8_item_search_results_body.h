#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kItemSearchResultsBodyPayloadSize      = 0x208;
inline constexpr std::size_t kItemSearchResultsBodyCapacity         = 64;
inline constexpr std::size_t kItemSearchResultsBodyCountOffset      = 0x00;
inline constexpr std::size_t kItemSearchResultsBodyItemIdsOffset    = 0x04;
inline constexpr std::size_t kItemSearchResultsBodyItemCountsOffset = 0x104;

struct ItemSearchResult
{
    std::uint32_t itemId   = 0;
    std::uint32_t numItems = 0;
};

[[nodiscard]] std::optional<SubPacket> BuildItemSearchResultsBodyPacket(
    std::uint32_t                     sourceActorId,
    std::span<const ItemSearchResult> results,
    std::size_t                       offset    = 0,
    std::uint32_t                     timestamp = 0);

} // namespace bahamut::protocol::map
