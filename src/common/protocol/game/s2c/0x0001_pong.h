#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t   kPongPacketPayloadSize = 0x20;
inline constexpr std::uint32_t kPongPacketFixedValue  = 0x14D;

[[nodiscard]] std::optional<SubPacket> BuildPongPacket(
    std::uint32_t playerActorId,
    std::uint32_t pingTime,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
