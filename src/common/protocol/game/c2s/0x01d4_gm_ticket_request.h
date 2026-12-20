#pragma once

#include "protocol/sub_packet.h"

#include <optional>

namespace bahamut::protocol::map
{

struct GMTicketRequestPacket
{
};

struct GMTicketRequestPacketParseResult
{
    std::optional<GMTicketRequestPacket> packet;
    PacketParseError                     error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] GMTicketRequestPacketParseResult ParseGMTicketRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
