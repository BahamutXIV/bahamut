#include "protocol/sub_packet.h"

#include "protocol/byte_buffer.h"

#include <limits>

namespace bahamut::protocol
{
namespace
{

std::optional<std::size_t> ExpectedSubPacketSize(const SubPacket& packet)
{
    std::size_t size = kSubPacketHeaderSize + packet.payload.size();

    if (packet.header.type == kGameMessageSubPacketType)
    {
        if (!packet.gameMessage.has_value())
        {
            return std::nullopt;
        }

        size += kGameMessageHeaderSize;
    }

    if (size > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    return size;
}

} // namespace

std::string_view ToString(PacketParseError error)
{
    switch (error)
    {
        case PacketParseError::None:
            return "none";
        case PacketParseError::Incomplete:
            return "incomplete";
        case PacketParseError::InvalidSize:
            return "invalid-size";
        case PacketParseError::InvalidOpcode:
            return "invalid-opcode";
        case PacketParseError::InvalidPayload:
            return "invalid-payload";
        case PacketParseError::SubPacketCountMismatch:
            return "subpacket-count-mismatch";
        case PacketParseError::InvalidGameMessageHeader:
            return "invalid-game-message-header";
    }

    return "unknown";
}

bool SubPacket::IsGameMessage() const
{
    return header.type == kGameMessageSubPacketType && gameMessage.has_value();
}

std::optional<std::uint16_t> SubPacket::GameOpcode() const
{
    if (!IsGameMessage())
    {
        return std::nullopt;
    }

    return gameMessage->opcode;
}

bool SubPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

bool SubPacketStreamParseResult::Succeeded() const
{
    return error == PacketParseError::None;
}

std::optional<SubPacket> MakeDirectSubPacket(
    std::uint16_t                 type,
    std::uint32_t                 sourceId,
    std::span<const std::uint8_t> payload)
{
    std::size_t size = kSubPacketHeaderSize + payload.size();
    if (size > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    SubPacket packet;
    packet.header.subpacketSize = static_cast<std::uint16_t>(size);
    packet.header.type          = type;
    packet.header.sourceId      = sourceId;
    packet.payload.assign(payload.begin(), payload.end());
    return packet;
}

std::optional<SubPacket> MakeGameMessageSubPacket(
    std::uint16_t                 opcode,
    std::uint32_t                 sourceId,
    std::span<const std::uint8_t> payload,
    std::uint32_t                 timestamp)
{
    std::size_t size = kSubPacketHeaderSize + kGameMessageHeaderSize + payload.size();
    if (size > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    SubPacket packet;
    packet.header.subpacketSize   = static_cast<std::uint16_t>(size);
    packet.header.type            = kGameMessageSubPacketType;
    packet.header.sourceId        = sourceId;
    packet.gameMessage            = GameMessageHeader{};
    packet.gameMessage->opcode    = opcode;
    packet.gameMessage->timestamp = timestamp;
    packet.payload.assign(payload.begin(), payload.end());
    return packet;
}

SubPacketParseResult ParseSubPacket(std::span<const std::uint8_t> bytes)
{
    if (bytes.size() < kSubPacketHeaderSize)
    {
        return { std::nullopt, PacketParseError::Incomplete, 0 };
    }

    ByteReader                   headerReader(bytes);
    std::optional<std::uint16_t> subpacketSize = headerReader.ReadUInt16();
    std::optional<std::uint16_t> type          = headerReader.ReadUInt16();
    std::optional<std::uint32_t> sourceId      = headerReader.ReadUInt32();
    std::optional<std::uint32_t> targetId      = headerReader.ReadUInt32();
    std::optional<std::uint32_t> unknown1      = headerReader.ReadUInt32();
    if (!subpacketSize.has_value() || !type.has_value() || !sourceId.has_value() || !targetId.has_value() || !unknown1.has_value())
    {
        return { std::nullopt, PacketParseError::InvalidSize, 0 };
    }

    SubPacket packet;
    packet.header.subpacketSize = *subpacketSize;
    packet.header.type          = *type;
    packet.header.sourceId      = *sourceId;
    packet.header.targetId      = *targetId;
    packet.header.unknown1      = *unknown1;

    if (packet.header.subpacketSize < kSubPacketHeaderSize)
    {
        return { std::nullopt, PacketParseError::InvalidSize, 0 };
    }

    if (bytes.size() < packet.header.subpacketSize)
    {
        return { std::nullopt, PacketParseError::Incomplete, 0 };
    }

    std::span<const std::uint8_t> body = bytes.subspan(
        kSubPacketHeaderSize,
        packet.header.subpacketSize - kSubPacketHeaderSize);

    if (packet.header.type == kGameMessageSubPacketType)
    {
        if (body.size() < kGameMessageHeaderSize)
        {
            return { std::nullopt, PacketParseError::InvalidGameMessageHeader, 0 };
        }

        ByteReader                   gameReader(body);
        std::optional<std::uint16_t> magic         = gameReader.ReadUInt16();
        std::optional<std::uint16_t> opcode        = gameReader.ReadUInt16();
        std::optional<std::uint32_t> unknown5      = gameReader.ReadUInt32();
        std::optional<std::uint32_t> gameTimestamp = gameReader.ReadUInt32();
        std::optional<std::uint32_t> unknown6      = gameReader.ReadUInt32();
        if (!magic.has_value() || !opcode.has_value() || !unknown5.has_value() || !gameTimestamp.has_value() || !unknown6.has_value())
        {
            return { std::nullopt, PacketParseError::InvalidGameMessageHeader, 0 };
        }

        GameMessageHeader gameHeader;
        gameHeader.magic     = *magic;
        gameHeader.opcode    = *opcode;
        gameHeader.unknown5  = *unknown5;
        gameHeader.timestamp = *gameTimestamp;
        gameHeader.unknown6  = *unknown6;
        packet.gameMessage   = gameHeader;

        std::optional<std::vector<std::uint8_t>> payload = gameReader.ReadBytes(gameReader.Remaining());
        if (!payload.has_value())
        {
            return { std::nullopt, PacketParseError::InvalidSize, 0 };
        }

        packet.payload = std::move(*payload);
    }
    else
    {
        packet.payload.assign(body.begin(), body.end());
    }

    return { std::move(packet), PacketParseError::None, packet.header.subpacketSize };
}

SubPacketStreamParseResult ParseSubPacketStream(std::span<const std::uint8_t> bytes)
{
    SubPacketStreamParseResult stream;

    while (stream.bytesRead < bytes.size())
    {
        SubPacketParseResult result = ParseSubPacket(bytes.subspan(stream.bytesRead));
        if (!result.Succeeded())
        {
            stream.error = result.error;
            return stream;
        }

        stream.bytesRead += result.bytesRead;
        stream.packets.push_back(std::move(*result.packet));
    }

    return stream;
}

std::optional<std::vector<std::uint8_t>> SerializeSubPacket(const SubPacket& packet)
{
    std::optional<std::size_t> expectedSize = ExpectedSubPacketSize(packet);
    if (!expectedSize.has_value())
    {
        return std::nullopt;
    }

    if (packet.header.subpacketSize != *expectedSize)
    {
        return std::nullopt;
    }

    ByteWriter writer(*expectedSize);
    bool       wroteHeader = writer.WriteUInt16(packet.header.subpacketSize) && writer.WriteUInt16(packet.header.type) && writer.WriteUInt32(packet.header.sourceId) && writer.WriteUInt32(packet.header.targetId) && writer.WriteUInt32(packet.header.unknown1);

    if (!wroteHeader)
    {
        return std::nullopt;
    }

    if (packet.header.type == kGameMessageSubPacketType)
    {
        const GameMessageHeader& gameHeader      = *packet.gameMessage;
        bool                     wroteGameHeader = writer.WriteUInt16(gameHeader.magic) && writer.WriteUInt16(gameHeader.opcode) && writer.WriteUInt32(gameHeader.unknown5) && writer.WriteUInt32(gameHeader.timestamp) && writer.WriteUInt32(gameHeader.unknown6);

        if (!wroteGameHeader)
        {
            return std::nullopt;
        }
    }

    if (!writer.WriteBytes(packet.payload))
    {
        return std::nullopt;
    }

    return writer.Data();
}

} // namespace bahamut::protocol
