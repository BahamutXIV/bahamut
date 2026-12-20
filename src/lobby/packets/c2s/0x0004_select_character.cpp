#include "packets/c2s/0x0004_select_character.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::lobby
{

bool SelectCharacterPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

SelectCharacterPacketParseResult ParseSelectCharacterPacket(const SubPacket& subPacket)
{
    if (!subPacket.IsGameMessage() || subPacket.GameOpcode() != static_cast<std::uint16_t>(LobbyOpcode::SelectCharacter))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kSelectCharacterPacketPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint64_t> sequence    = reader.ReadUInt64();
    std::optional<std::uint32_t> characterId = reader.ReadUInt32();
    std::optional<std::uint32_t> unknownId   = reader.ReadUInt32();
    std::optional<std::uint64_t> ticket      = reader.ReadUInt64();

    if (!sequence.has_value() || !characterId.has_value() || !unknownId.has_value() || !ticket.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { SelectCharacterPacket{ *sequence, *characterId, *unknownId, *ticket }, PacketParseError::None };
}

std::optional<SubPacket> BuildSelectCharacterPacket(
    const SelectCharacterPacket& packet,
    std::uint32_t                timestamp)
{
    ByteWriter writer(kSelectCharacterPacketPayloadSize);
    if (!writer.WriteUInt64(packet.sequence) || !writer.WriteUInt32(packet.characterId) || !writer.WriteUInt32(packet.unknownId) || !writer.WriteUInt64(packet.ticket))
    {
        return std::nullopt;
    }

    return MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(LobbyOpcode::SelectCharacter),
        0,
        writer.Bytes(),
        timestamp);
}

} // namespace bahamut::protocol::lobby
