#include "protocol/game/c2s/0x01d4_gm_ticket_request.h"

#include "protocol/opcodes.h"

#include <cstdint>

namespace bahamut::protocol::map
{

bool GMTicketRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

GMTicketRequestPacketParseResult ParseGMTicketRequestPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::GMTicketRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    return { GMTicketRequestPacket{}, PacketParseError::None };
}

} // namespace bahamut::protocol::map
