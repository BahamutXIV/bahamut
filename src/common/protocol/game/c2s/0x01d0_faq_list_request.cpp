#include "protocol/game/c2s/0x01d0_faq_list_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

bool FaqListRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

FaqListRequestPacketParseResult ParseFaqListRequestPacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::FaqListRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kFaqListRequestPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> languageCode = reader.ReadUInt32();
    std::optional<std::uint32_t> unknown      = reader.ReadUInt32();
    if (!languageCode.has_value() || !unknown.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { FaqListRequestPacket{ *languageCode, *unknown }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
