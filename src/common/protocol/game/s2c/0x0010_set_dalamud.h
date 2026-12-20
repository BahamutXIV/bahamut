#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

// 0 shows the grown moon; client clear-all values hide it.
inline constexpr std::uint8_t kSetDalamudMoonLevel   = 0;
inline constexpr std::uint8_t kSetDalamudHiddenLevel = 255;

[[nodiscard]] std::optional<SubPacket> BuildSetDalamudPacket(
    std::uint32_t playerActorId,
    std::uint8_t  dalamudLevel,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
