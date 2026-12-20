#include "protocol/game/c2s/0x01d1_faq_body_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

bool FaqBodyRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

FaqBodyRequestPacketParseResult ParseFaqBodyRequestPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::FaqBodyRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kFaqBodyRequestPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> faqIndex     = reader.ReadUInt32();
    std::optional<std::uint32_t> languageCode = reader.ReadUInt32();
    if (!faqIndex.has_value() || !languageCode.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { FaqBodyRequestPacket{ *faqIndex, *languageCode }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
