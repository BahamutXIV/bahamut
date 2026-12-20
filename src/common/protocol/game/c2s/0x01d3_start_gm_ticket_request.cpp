#include "protocol/game/c2s/0x01d3_start_gm_ticket_request.h"

#include "protocol/opcodes.h"

#include <cstdint>

namespace bahamut::protocol::map
{

bool StartGMTicketRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

StartGMTicketRequestPacketParseResult ParseStartGMTicketRequestPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::StartGMTicketRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    return { StartGMTicketRequestPacket{}, PacketParseError::None };
}

} // namespace bahamut::protocol::map
