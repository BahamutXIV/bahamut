#include "protocol/game/c2s/0x01d5_gm_support_ticket.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <span>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::ReadNulTerminatedText;

bool GMSupportTicketPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

GMSupportTicketPacketParseResult ParseGMSupportTicketPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::GMSupportTicket))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kGmSupportTicketHeaderSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> languageCode = reader.ReadUInt32();
    std::optional<std::uint32_t> issueIndex   = reader.ReadUInt32();
    if (!languageCode.has_value() || !issueIndex.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    const std::size_t titleStart = kGmSupportTicketHeaderSize;
    const std::size_t titleAvailable =
        std::min(kGmSupportTicketTitleSize, subPacket.payload.size() - titleStart);
    const std::span<const std::uint8_t> titleBytes(
        subPacket.payload.data() + titleStart,
        titleAvailable);

    const std::size_t                   bodyStart     = titleStart + kGmSupportTicketTitleSize;
    const std::size_t                   bodyAvailable = subPacket.payload.size() > bodyStart
                                                            ? std::min(kGmSupportTicketBodySize, subPacket.payload.size() - bodyStart)
                                                            : 0;
    const std::span<const std::uint8_t> bodyBytes(
        bodyAvailable == 0 ? subPacket.payload.data() : subPacket.payload.data() + bodyStart,
        bodyAvailable);

    return {
        GMSupportTicketPacket{
            *languageCode,
            *issueIndex,
            ReadNulTerminatedText(titleBytes),
            ReadNulTerminatedText(bodyBytes) },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::map
