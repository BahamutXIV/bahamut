#pragma once

#include "protocol/sub_packet.h"

#include <optional>

namespace bahamut::protocol::map
{

struct EndGMTicketRequestPacket
{
};

struct EndGMTicketRequestPacketParseResult
{
    std::optional<EndGMTicketRequestPacket> packet;
    PacketParseError                        error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] EndGMTicketRequestPacketParseResult ParseEndGMTicketRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
