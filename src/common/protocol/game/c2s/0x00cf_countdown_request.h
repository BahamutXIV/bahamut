#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace bahamut::protocol::map
{

struct CountdownRequestPacket
{
    std::uint8_t  countdownLength = 0;
    std::uint64_t syncTime        = 0;
    std::string   text;
};

struct CountdownRequestPacketParseResult
{
    std::optional<CountdownRequestPacket> packet;
    PacketParseError                      error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] CountdownRequestPacketParseResult ParseCountdownRequestPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
