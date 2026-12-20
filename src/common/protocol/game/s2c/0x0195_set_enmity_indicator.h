#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t   kSetEnmityIndicatorPayloadSize  = 0x08;
inline constexpr std::size_t   kSetEnmityIndicatorTargetOffset = 0x00;
inline constexpr std::size_t   kSetEnmityIndicatorAmountOffset = 0x04;
inline constexpr std::uint32_t kSetEnmityIndicatorNoTarget     = 0xE0000000;
inline constexpr std::uint16_t kSetEnmityIndicatorAmountLocked = 0xFFFF;

[[nodiscard]] std::optional<SubPacket> BuildSetEnmityIndicatorPacket(
    std::uint32_t bnpcActorId,
    std::uint32_t targetActorId,
    std::uint16_t enmityAmount,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
