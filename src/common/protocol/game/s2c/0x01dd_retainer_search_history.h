#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t  kRetainerSearchHistoryPayloadSize    = 0x100;
inline constexpr std::size_t  kRetainerSearchHistoryFirstRowOffset = 0x10;
inline constexpr std::size_t  kRetainerSearchHistoryRowStride      = 0x80;
inline constexpr std::size_t  kRetainerSearchHistoryCountOffset    = 0x12;
inline constexpr std::size_t  kRetainerSearchHistoryEndedOffset    = 0x14;
inline constexpr std::uint8_t kRetainerSearchHistoryEndedValue     = 2;

[[nodiscard]] std::optional<SubPacket> BuildRetainerSearchHistoryPacket(
    std::uint32_t sourceActorId,
    std::uint8_t  count,
    bool          hasEnded,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
