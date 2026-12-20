#include "protocol/game/c2s/0x0006_login.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{
namespace
{

inline constexpr std::size_t kLanguageCodePayloadSize = 0x08;

} // namespace

bool LanguageCodePacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

LanguageCodePacketParseResult ParseLanguageCodePacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::Login))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() != kLanguageCodePayloadSize)
    {
        return {
            std::nullopt,
            subPacket.payload.size() < kLanguageCodePayloadSize
                ? PacketParseError::Incomplete
                : PacketParseError::InvalidPayload
        };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> unknown      = reader.ReadUInt32();
    std::optional<std::uint32_t> languageCode = reader.ReadUInt32();
    if (!unknown.has_value() || !languageCode.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { LanguageCodePacket{ *unknown, *languageCode }, PacketParseError::None };
}

std::optional<SubPacket> BuildLoginPacket(
    std::uint32_t sessionId,
    std::uint32_t languageCode,
    std::uint32_t timestamp)
{
    ByteWriter payload(kLanguageCodePayloadSize);
    if (!payload.WriteUInt32(0) || !payload.WriteUInt32(languageCode))
    {
        return std::nullopt;
    }

    std::optional<SubPacket> packet = MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(MapClientOpcode::Login),
        sessionId,
        payload.Bytes(),
        timestamp);
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

} // namespace bahamut::protocol::map
