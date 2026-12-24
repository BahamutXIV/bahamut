#include "packets/s2c/0x000f_select_character_confirm.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::lobby
{

std::optional<SubPacket> BuildSelectCharacterConfirmPacket(
    const SelectCharacterConfirmPacket& packet,
    std::uint32_t                       timestamp)
{
    ByteWriter writer(kSelectCharacterConfirmPayloadSize);
    if (!writer.WriteUInt64(packet.sequence) || !writer.WriteUInt32(packet.admissionCredential) || !writer.WriteUInt32(packet.characterId) || !writer.WriteUInt32(0) || !WritePaddedAscii(writer, packet.sessionToken, kLobbySessionTokenConfirmSize) || !writer.WriteUInt16(packet.worldPort) || !WritePaddedAscii(writer, packet.worldAddress, kLobbyWorldAddressSize) || !WritePaddedAscii(writer, {}, kLobbyWorldAddressReservedSize) || !writer.WriteUInt64(packet.selectCharacterTicket))
    {
        return std::nullopt;
    }

    return MakeLobbyGameMessage(LobbyOpcode::SelectCharacterConfirm, writer, timestamp);
}

bool SelectCharacterConfirmParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

SelectCharacterConfirmParseResult ParseSelectCharacterConfirmPacket(const SubPacket& subPacket)
{
    if (!subPacket.IsGameMessage() || subPacket.GameOpcode() != static_cast<std::uint16_t>(LobbyOpcode::SelectCharacterConfirm))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kSelectCharacterConfirmPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                               reader(subPacket.payload);
    std::optional<std::uint64_t>             sequence              = reader.ReadUInt64();
    std::optional<std::uint32_t>             admissionCredential   = reader.ReadUInt32();
    std::optional<std::uint32_t>             characterId           = reader.ReadUInt32();
    std::optional<std::uint32_t>             reserved              = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> sessionTokenBytes     = reader.ReadBytes(kLobbySessionTokenConfirmSize);
    std::optional<std::uint16_t>             worldPort             = reader.ReadUInt16();
    std::optional<std::vector<std::uint8_t>> worldAddressBytes     = reader.ReadBytes(kLobbyWorldAddressSize);
    std::optional<std::vector<std::uint8_t>> addressReserved       = reader.ReadBytes(kLobbyWorldAddressReservedSize);
    std::optional<std::uint64_t>             selectCharacterTicket = reader.ReadUInt64();

    if (!sequence.has_value() || !admissionCredential.has_value() || !characterId.has_value() || !reserved.has_value() || !sessionTokenBytes.has_value() || !worldPort.has_value() || !worldAddressBytes.has_value() || !addressReserved.has_value() || !selectCharacterTicket.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::optional<std::string> sessionToken = DecodeNullTrimmedAscii(*sessionTokenBytes);
    std::optional<std::string> worldAddress = DecodeNullTrimmedAscii(*worldAddressBytes);
    if (!sessionToken.has_value() || !worldAddress.has_value())
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    SelectCharacterConfirmPacket packet;
    packet.sequence              = *sequence;
    packet.admissionCredential   = *admissionCredential;
    packet.characterId           = *characterId;
    packet.sessionToken          = *sessionToken;
    packet.worldAddress          = *worldAddress;
    packet.worldPort             = *worldPort;
    packet.selectCharacterTicket = *selectCharacterTicket;

    return { packet, PacketParseError::None };
}

} // namespace bahamut::protocol::lobby
