#pragma once

#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

inline bool HasOpcode(
    const bahamut::protocol::SubPacket& packet,
    bahamut::protocol::MapServerOpcode  opcode)
{
    std::optional<std::uint16_t> gameOpcode = packet.GameOpcode();
    return gameOpcode.has_value() && *gameOpcode == static_cast<std::uint16_t>(opcode);
}
