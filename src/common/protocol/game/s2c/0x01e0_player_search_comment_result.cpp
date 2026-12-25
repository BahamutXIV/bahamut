#include "protocol/game/s2c/0x01e0_player_search_comment_result.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

std::size_t PlayerSearchCommentChunkCount(
    std::span<const support::PlayerSearchResult> results, std::size_t offset)
{
    std::size_t used  = 0;
    std::size_t count = 0;
    while (offset < results.size() && count < std::numeric_limits<std::int8_t>::max() &&
           offset <= std::numeric_limits<std::uint8_t>::max())
    {
        const std::size_t size = kPlayerSearchCommentResultEntryHeaderSize + 1 +
                                 std::min(results[offset].comment.size(), kPlayerSearchCommentResultMaxCommentSize);
        // The client admits an entry only while the block total stays below its size.
        if (size >= kPlayerSearchCommentResultBlockSize - used)
        {
            break;
        }
        used += size;
        ++count;
        ++offset;
    }
    return count;
}

std::optional<SubPacket> BuildPlayerSearchCommentResultPacket(
    std::uint32_t                                sourceActorId,
    std::uint32_t                                searchSessionId,
    support::PlayerSearchCompletion              completion,
    std::span<const support::PlayerSearchResult> results,
    std::size_t                                  offset,
    std::uint32_t                                timestamp)
{
    const std::size_t count = PlayerSearchCommentChunkCount(results, offset);
    if (offset < results.size() && count == 0)
    {
        return std::nullopt;
    }
    std::vector<std::uint8_t> payload(kPlayerSearchCommentResultPayloadSize, 0);
    if (!support::WriteUInt32At(payload, 0, searchSessionId))
    {
        return std::nullopt;
    }
    payload[kPlayerSearchCommentResultCountOffset]      = static_cast<std::uint8_t>(count);
    payload[kPlayerSearchCommentResultResultCodeOffset] = static_cast<std::uint8_t>(completion);
    std::size_t cursor                                  = kPlayerSearchCommentResultHeaderSize;
    // xivl-client-structs:docs/search-recruitment-wire-contract.md#player-search-results-and-completion.
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto&       comment    = results[offset + index].comment;
        const std::size_t length     = std::min(comment.size(), kPlayerSearchCommentResultMaxCommentSize);
        const auto        wireLength = static_cast<std::uint16_t>(length + 1);
        payload[cursor]              = static_cast<std::uint8_t>(offset + index);
        payload[cursor + 1]          = static_cast<std::uint8_t>(wireLength >> 8);
        payload[cursor + 2]          = static_cast<std::uint8_t>(wireLength);
        std::copy_n(comment.begin(), length, payload.begin() + cursor + 3);
        cursor += 3 + wireLength;
    }
    return support::MakeMapServerPacket(
        MapServerOpcode::PlayerSearchCommentResult, sourceActorId, std::move(payload), timestamp);
}

} // namespace bahamut::protocol::map
