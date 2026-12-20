#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

struct UpdatePlayerPositionPacket
{
    std::uint64_t timestamp = 0;
    float         x         = 0.000F;
    float         y         = 0.000F;
    float         z         = 0.000F;
    float         rotation  = 0.000F;
    std::uint16_t moveState = 0;
};

struct UpdatePlayerPositionPacketParseResult
{
    std::optional<UpdatePlayerPositionPacket> packet;
    PacketParseError                          error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] UpdatePlayerPositionPacketParseResult ParseUpdatePlayerPositionPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
