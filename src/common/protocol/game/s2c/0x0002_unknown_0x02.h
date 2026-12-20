#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kUnknown0x02PacketPayloadSize   = 0x10;
inline constexpr std::size_t kUnknown0x02PlayerActorIdOffset = 0x08;

[[nodiscard]] std::optional<SubPacket> BuildUnknown0x02Packet(
    std::uint32_t playerActorId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
