#include "protocol/game/c2s/0x01d2_gm_ticket_issues_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

bool GMTicketIssuesRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

GMTicketIssuesRequestPacketParseResult ParseGMTicketIssuesRequestPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::GMTicketIssuesRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kGmTicketIssuesRequestPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> languageCode = reader.ReadUInt32();
    if (!languageCode.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { GMTicketIssuesRequestPacket{ *languageCode }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
