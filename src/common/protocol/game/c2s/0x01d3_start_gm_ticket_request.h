#pragma once

#include "protocol/sub_packet.h"

#include <optional>

namespace bahamut::protocol::map
{

struct StartGMTicketRequestPacket
{
};

struct StartGMTicketRequestPacketParseResult
{
    std::optional<StartGMTicketRequestPacket> packet;
    PacketParseError                          error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] StartGMTicketRequestPacketParseResult ParseStartGMTicketRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
