#include "packets/c2s/0x000b_character_modify.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::lobby
{

bool CharacterModifyPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

CharacterModifyPacketParseResult ParseCharacterModifyPacket(const SubPacket& subPacket)
{
    if (!subPacket.IsGameMessage() || subPacket.GameOpcode() != static_cast<std::uint16_t>(LobbyOpcode::CharacterModify))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kCharacterModifyPacketPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                               reader(subPacket.payload);
    std::optional<std::uint64_t>             sequence    = reader.ReadUInt64();
    std::optional<std::uint32_t>             characterId = reader.ReadUInt32();
    std::optional<std::uint32_t>             personType  = reader.ReadUInt32();
    std::optional<std::uint8_t>              slot        = reader.ReadUInt8();
    std::optional<std::uint8_t>              command     = reader.ReadUInt8();
    std::optional<std::uint16_t>             worldId     = reader.ReadUInt16();
    std::optional<std::vector<std::uint8_t>> characterName =
        reader.ReadBytes(kCharacterModifyPacketNameSize);
    std::optional<std::vector<std::uint8_t>> characterInfoEncoded =
        reader.ReadBytes(kCharacterModifyPacketInfoSize);

    if (!sequence.has_value() || !characterId.has_value() || !personType.has_value() || !slot.has_value() || !command.has_value() || !worldId.has_value() || !characterName.has_value() || !characterInfoEncoded.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::optional<std::string> decodedName = DecodeNullTrimmedAscii(*characterName);
    std::optional<std::string> decodedInfo = DecodeNullTrimmedAscii(*characterInfoEncoded);
    if (!decodedName.has_value() || !decodedInfo.has_value())
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    return {
        CharacterModifyPacket{
            *sequence,
            *characterId,
            *personType,
            *slot,
            *command,
            *worldId,
            *decodedName,
            *decodedInfo },
        PacketParseError::None
    };
}

} // namespace bahamut::protocol::lobby
