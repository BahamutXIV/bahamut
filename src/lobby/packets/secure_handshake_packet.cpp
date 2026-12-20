#include "packets/secure_handshake_packet.h"

#include "packets/support/wire_util.h"
#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"

#include <span>
#include <utility>

namespace bahamut::protocol::lobby
{

bool SecurityHandshakePacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

bool HasSecurityHandshakePacketSize(std::span<const std::uint8_t> bytes)
{
    std::optional<BasePacketHeader> header = ReadBasePacketHeader(bytes);
    return header.has_value() && header->packetSize == kSecurityHandshakeBasePacketSize;
}

SecurityHandshakePacketParseResult ParseSecurityHandshakePacket(
    std::span<const std::uint8_t> bytes)
{
    std::optional<BasePacketHeader> header = ReadBasePacketHeader(bytes);
    if (!header.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete, 0 };
    }

    if (header->packetSize != kSecurityHandshakeBasePacketSize)
    {
        return { std::nullopt, PacketParseError::InvalidSize, 0 };
    }

    if (bytes.size() < header->packetSize)
    {
        return { std::nullopt, PacketParseError::Incomplete, 0 };
    }

    std::span<const std::uint8_t> payload = bytes.subspan(
        kBasePacketHeaderSize,
        kSecurityHandshakePayloadSize);

    if (payload[kSecurityHandshakeTicketPhraseOffset] != kSecurityHandshakeTicketMarker)
    {
        return { std::nullopt, PacketParseError::InvalidPayload, header->packetSize };
    }

    std::span<const std::uint8_t> ticketBytes = payload.subspan(
        kSecurityHandshakeTicketPhraseOffset,
        kSecurityHandshakeTicketPhraseSize);
    std::optional<std::string> ticketPhrase = DecodeNullTrimmedAscii(ticketBytes);
    if (!ticketPhrase.has_value())
    {
        return { std::nullopt, PacketParseError::InvalidPayload, header->packetSize };
    }

    // The span is exactly four bytes, so this read cannot fail.
    ByteReader clientNumberReader(payload.subspan(
        kSecurityHandshakeClientNumberOffset,
        sizeof(std::uint32_t)));

    SecurityHandshakePacket packet;
    packet.header       = *header;
    packet.ticketPhrase = *ticketPhrase;
    packet.clientNumber = *clientNumberReader.ReadUInt32();
    return { std::move(packet), PacketParseError::None, header->packetSize };
}

} // namespace bahamut::protocol::lobby
