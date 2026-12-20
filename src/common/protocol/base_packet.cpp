#include "protocol/base_packet.h"

#include "protocol/byte_buffer.h"

#include <limits>

namespace bahamut::protocol
{

bool BasePacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

std::optional<BasePacket> MakeBasePacket(
    ConnectionType             connectionType,
    bool                       isAuthenticated,
    std::span<const SubPacket> subPackets,
    std::uint64_t              timestamp)
{
    if (subPackets.size() > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    BasePacket packet;
    packet.header.isAuthenticated = isAuthenticated;
    packet.header.isCompressed    = false;
    packet.header.connectionType  = connectionType;
    packet.header.numSubpackets   = static_cast<std::uint16_t>(subPackets.size());
    packet.header.timestamp       = timestamp;
    packet.subPackets.assign(subPackets.begin(), subPackets.end());

    for (const SubPacket& subPacket : packet.subPackets)
    {
        std::optional<std::vector<std::uint8_t>> bytes = SerializeSubPacket(subPacket);
        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        packet.payload.insert(packet.payload.end(), bytes->begin(), bytes->end());
    }

    std::size_t packetSize = kBasePacketHeaderSize + packet.payload.size();
    if (packetSize > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    packet.header.packetSize = static_cast<std::uint16_t>(packetSize);
    return packet;
}

std::optional<BasePacketHeader> ReadBasePacketHeader(std::span<const std::uint8_t> bytes)
{
    if (bytes.size() < kBasePacketHeaderSize)
    {
        return std::nullopt;
    }

    // The size check above covers every field read, so none can fail.
    ByteReader reader(bytes);

    BasePacketHeader header;
    header.isAuthenticated = *reader.ReadUInt8() != 0;
    header.isCompressed    = *reader.ReadUInt8() != 0;
    header.connectionType  = static_cast<ConnectionType>(*reader.ReadUInt16());
    header.packetSize      = *reader.ReadUInt16();
    header.numSubpackets   = *reader.ReadUInt16();
    header.timestamp       = *reader.ReadUInt64();
    return header;
}

BasePacketParseResult ParseBasePacket(std::span<const std::uint8_t> bytes)
{
    std::optional<BasePacketHeader> header = ReadBasePacketHeader(bytes);
    if (!header.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete, 0 };
    }

    if (header->packetSize < kBasePacketHeaderSize)
    {
        return { std::nullopt, PacketParseError::InvalidSize, 0 };
    }

    if (bytes.size() < header->packetSize)
    {
        return { std::nullopt, PacketParseError::Incomplete, 0 };
    }

    BasePacket packet;
    packet.header = *header;

    std::span<const std::uint8_t> payload = bytes.subspan(
        kBasePacketHeaderSize,
        header->packetSize - kBasePacketHeaderSize);
    packet.payload.assign(payload.begin(), payload.end());

    if (packet.header.isCompressed)
    {
        // Compressed payloads cannot be decoded structurally into subpackets.
        return { std::nullopt, PacketParseError::UnsupportedCompression, 0 };
    }

    if (packet.header.numSubpackets > packet.payload.size() / kSubPacketHeaderSize)
    {
        return { std::nullopt, PacketParseError::SubPacketCountMismatch, 0 };
    }

    SubPacketStreamParseResult stream = ParseSubPacketStream(packet.payload);
    if (!stream.Succeeded())
    {
        return { std::nullopt, stream.error, 0 };
    }

    if (stream.packets.size() != packet.header.numSubpackets)
    {
        return { std::nullopt, PacketParseError::SubPacketCountMismatch, 0 };
    }

    packet.subPackets = std::move(stream.packets);

    return { std::move(packet), PacketParseError::None, header->packetSize };
}

std::optional<std::vector<std::uint8_t>> SerializeBasePacket(const BasePacket& packet)
{
    std::size_t packetSize = kBasePacketHeaderSize + packet.payload.size();
    if (packetSize > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    if (packet.header.packetSize != packetSize)
    {
        return std::nullopt;
    }

    if (!packet.header.isCompressed && packet.header.numSubpackets != packet.subPackets.size())
    {
        return std::nullopt;
    }

    ByteWriter writer(packetSize);
    bool       wroteHeader = writer.WriteUInt8(packet.header.isAuthenticated ? 1 : 0) && writer.WriteUInt8(packet.header.isCompressed ? 1 : 0) && writer.WriteUInt16(static_cast<std::uint16_t>(packet.header.connectionType)) && writer.WriteUInt16(packet.header.packetSize) && writer.WriteUInt16(packet.header.numSubpackets) && writer.WriteUInt64(packet.header.timestamp);

    if (!wroteHeader)
    {
        return std::nullopt;
    }

    if (!writer.WriteBytes(packet.payload))
    {
        return std::nullopt;
    }

    return writer.Data();
}

BasePacketFrameMeasureResult MeasureBasePacketFrame(std::span<const std::uint8_t> bytes)
{
    std::optional<BasePacketHeader> header = ReadBasePacketHeader(bytes);
    if (!header.has_value())
    {
        return { BasePacketFrameMeasure::NeedMoreBytes, 0 };
    }

    if (header->packetSize < kBasePacketHeaderSize)
    {
        return { BasePacketFrameMeasure::Invalid, 0 };
    }

    return { BasePacketFrameMeasure::Frame, header->packetSize };
}

} // namespace bahamut::protocol
