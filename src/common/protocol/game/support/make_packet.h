#pragma once

#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::protocol::game::support
{

[[nodiscard]] inline std::optional<protocol::SubPacket> MakeMapServerPacket(
    protocol::MapServerOpcode     opcode,
    std::uint32_t                 sourceActorId,
    std::span<const std::uint8_t> payload,
    std::uint32_t                 timestamp)
{
    return protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(opcode),
        sourceActorId,
        payload,
        timestamp);
}

// A packet whose payload is payloadSize zero bytes.
[[nodiscard]] inline std::optional<protocol::SubPacket> MakeZeroPayloadMapServerPacket(
    protocol::MapServerOpcode opcode,
    std::uint32_t             sourceActorId,
    std::size_t               payloadSize,
    std::uint32_t             timestamp)
{
    return MakeMapServerPacket(
        opcode,
        sourceActorId,
        std::vector<std::uint8_t>(payloadSize, 0),
        timestamp);
}

} // namespace bahamut::protocol::game::support
