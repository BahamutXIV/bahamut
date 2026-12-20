#include "protocol/game/s2c/0x01d8_item_search_results_body.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::WriteUInt32At;

std::optional<SubPacket> BuildItemSearchResultsBodyPacket(
    std::uint32_t                     sourceActorId,
    std::span<const ItemSearchResult> results,
    std::size_t                       offset,
    std::uint32_t                     timestamp)
{
    std::vector<std::uint8_t> payload(kItemSearchResultsBodyPayloadSize, 0);
    const std::size_t         count = offset < results.size()
                                          ? std::min(results.size() - offset, kItemSearchResultsBodyCapacity)
                                          : 0;

    if (!WriteUInt32At(
            payload,
            kItemSearchResultsBodyCountOffset,
            static_cast<std::uint32_t>(count)))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < count; ++index)
    {
        const ItemSearchResult& result = results[offset + index];
        if (!WriteUInt32At(
                payload,
                kItemSearchResultsBodyItemIdsOffset + (index * sizeof(std::uint32_t)),
                result.itemId) ||
            !WriteUInt32At(
                payload,
                kItemSearchResultsBodyItemCountsOffset + (index * sizeof(std::uint32_t)),
                result.numItems))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(
        MapServerOpcode::ItemSearchResultsBody,
        sourceActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
