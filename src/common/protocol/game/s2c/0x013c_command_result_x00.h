#pragma once

#include "protocol/game/s2c/command_results.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kCommandResultX00PayloadSize = 0x28;

inline constexpr std::uint16_t kCommandResultX00Footer = 0x0810;

[[nodiscard]] std::optional<SubPacket> BuildCommandResultX00Packet(
    std::uint32_t sourceActorId,
    std::uint32_t animationId,
    std::uint16_t commandId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
