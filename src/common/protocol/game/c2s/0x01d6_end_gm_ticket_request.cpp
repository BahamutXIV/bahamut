#include "protocol/game/c2s/0x01d6_end_gm_ticket_request.h"

#include "protocol/opcodes.h"

#include <cstdint>

namespace bahamut::protocol::map
{

bool EndGMTicketRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

EndGMTicketRequestPacketParseResult ParseEndGMTicketRequestPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::EndGMTicketRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    return { EndGMTicketRequestPacket{}, PacketParseError::None };
}

} // namespace bahamut::protocol::map
