#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kEventConditionNameLimit = 0x24;

[[nodiscard]] std::optional<SubPacket> BuildSetTalkEventConditionPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    bool             nonBlocking = false,
    std::uint32_t    timestamp   = 0);

[[nodiscard]] std::optional<SubPacket> BuildSetTalkEventConditionPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    std::uint8_t     priority,
    std::uint8_t     nonBlocking,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::map
