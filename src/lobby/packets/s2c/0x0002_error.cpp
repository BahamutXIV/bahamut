#include "packets/s2c/0x0002_error.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::lobby
{

std::optional<SubPacket> BuildErrorPacket(
    const ErrorPacket& packet,
    std::uint32_t      timestamp)
{
    constexpr std::size_t kErrorHeaderSize = sizeof(std::uint64_t) + sizeof(std::uint32_t) + sizeof(std::uint32_t) + sizeof(std::uint32_t);

    if (!IsAscii(packet.message) || packet.message.size() > kErrorPacketPayloadSize - kErrorHeaderSize)
    {
        return std::nullopt;
    }

    ByteWriter                writer(kErrorPacketPayloadSize);
    std::vector<std::uint8_t> messageBytes;
    messageBytes.reserve(packet.message.size());
    for (char character : packet.message)
    {
        messageBytes.push_back(static_cast<std::uint8_t>(character));
    }

    if (!writer.WriteUInt64(packet.sequence) || !writer.WriteUInt32(packet.errorCode) || !writer.WriteUInt32(packet.statusCode) || !writer.WriteUInt32(packet.textId) || !writer.WriteBytes(messageBytes) || !PadPayload(writer))
    {
        return std::nullopt;
    }

    return MakeLobbyGameMessage(LobbyOpcode::Error, writer, timestamp);
}

bool ErrorPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

ErrorPacketParseResult ParseErrorPacket(const SubPacket& subPacket)
{
    if (!subPacket.IsGameMessage() || subPacket.GameOpcode() != static_cast<std::uint16_t>(LobbyOpcode::Error))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint64_t> sequence   = reader.ReadUInt64();
    std::optional<std::uint32_t> errorCode  = reader.ReadUInt32();
    std::optional<std::uint32_t> statusCode = reader.ReadUInt32();
    std::optional<std::uint32_t> textId     = reader.ReadUInt32();
    if (!sequence.has_value() || !errorCode.has_value() || !statusCode.has_value() || !textId.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::optional<std::vector<std::uint8_t>> messageBytes = reader.ReadBytes(reader.Remaining());
    if (!messageBytes.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::optional<std::string> message = DecodeNullTrimmedAscii(*messageBytes);
    if (!message.has_value())
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    ErrorPacket packet{ *sequence, *errorCode, *statusCode, *textId, *message };
    return { packet, PacketParseError::None };
}

} // namespace bahamut::protocol::lobby
