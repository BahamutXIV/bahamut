#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t  kRetainerSearchHistoryPayloadSize    = 0x100;
inline constexpr std::size_t  kRetainerSearchHistoryFirstRowOffset = 0x10;
inline constexpr std::size_t  kRetainerSearchHistoryRowStride      = 0x50;
inline constexpr std::size_t  kRetainerSearchHistoryCountOffset    = 0x0C;
inline constexpr std::size_t  kRetainerSearchHistoryEndedOffset    = 0x0E;
inline constexpr std::uint8_t kRetainerSearchHistoryEndedValue     = 2;

// The row count stays zero until rows exist: the client divides by each row's quantity.
// xivl-decomp:docs/net/item-search-exchange.md#history-0x01da-request-and-0x01dd-reply
[[nodiscard]] std::optional<SubPacket> BuildRetainerSearchHistoryPacket(
    std::uint32_t sourceActorId,
    bool          hasEnded,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
