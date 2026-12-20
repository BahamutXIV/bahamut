#pragma once

#include "protocol/game/support/search_types.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

inline constexpr std::size_t kPlayerSearchCommentResultPayloadSize         = 0x268;
inline constexpr std::size_t kPlayerSearchCommentResultMaxCommentSize      = 596;
inline constexpr std::size_t kPlayerSearchCommentResultHeaderSize          = 0x0C;
inline constexpr std::size_t kPlayerSearchCommentResultBlockSize           = 600;
inline constexpr std::size_t kPlayerSearchCommentResultEntryHeaderSize     = 3;
inline constexpr std::size_t kPlayerSearchCommentResultSessionIdOffset     = 0x00;
inline constexpr std::size_t kPlayerSearchCommentResultCountOffset         = 0x04;
inline constexpr std::size_t kPlayerSearchCommentResultResultCodeOffset    = 0x06;
inline constexpr std::size_t kPlayerSearchCommentResultIndexOffset         = 0x0C;
inline constexpr std::size_t kPlayerSearchCommentResultCommentLengthOffset = 0x0D;
inline constexpr std::size_t kPlayerSearchCommentResultCommentOffset       = 0x0F;

[[nodiscard]] std::size_t PlayerSearchCommentChunkCount(
    std::span<const support::PlayerSearchResult> results, std::size_t offset);

[[nodiscard]] std::optional<SubPacket> BuildPlayerSearchCommentResultPacket(
    std::uint32_t                                sourceActorId,
    std::uint32_t                                searchSessionId,
    support::PlayerSearchCompletion              completion,
    std::span<const support::PlayerSearchResult> results,
    std::size_t                                  offset    = 0,
    std::uint32_t                                timestamp = 0);

} // namespace bahamut::protocol::map
