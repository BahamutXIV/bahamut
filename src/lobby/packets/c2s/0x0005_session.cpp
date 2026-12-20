#include "packets/c2s/0x0005_session.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::lobby
{

bool SessionPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

SessionPacketParseResult ParseSessionPacket(const SubPacket& subPacket)
{
    if (!subPacket.IsGameMessage() || subPacket.GameOpcode() != static_cast<std::uint16_t>(LobbyOpcode::Session))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kSessionPacketPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                               reader(subPacket.payload);
    std::optional<std::uint64_t>             sequence     = reader.ReadUInt64();
    std::optional<std::uint32_t>             reserved0    = reader.ReadUInt32();
    std::optional<std::uint32_t>             reserved1    = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> sessionBytes = reader.ReadBytes(kSessionPacketTokenSize);
    std::optional<std::vector<std::uint8_t>> versionBytes = reader.ReadBytes(kSessionPacketVersionSize);

    if (!sequence.has_value() || !reserved0.has_value() || !reserved1.has_value() || !sessionBytes.has_value() || !versionBytes.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::optional<std::string> session = DecodeNullTrimmedAscii(*sessionBytes);
    std::optional<std::string> version = DecodeNullTrimmedAscii(*versionBytes);
    if (!session.has_value() || !version.has_value())
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    return { SessionPacket{ *sequence, *session, *version }, PacketParseError::None };
}

std::optional<SubPacket> BuildSessionPacket(
    std::uint64_t    sequence,
    std::string_view session,
    std::string_view version,
    std::uint32_t    timestamp)
{
    ByteWriter writer(kSessionPacketPayloadSize);
    if (!writer.WriteUInt64(sequence) || !writer.WriteUInt32(0) || !writer.WriteUInt32(0) || !WritePaddedAscii(writer, session, kSessionPacketTokenSize) || !WritePaddedAscii(writer, version, kSessionPacketVersionSize))
    {
        return std::nullopt;
    }

    return MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(LobbyOpcode::Session),
        0,
        writer.Bytes(),
        timestamp);
}

} // namespace bahamut::protocol::lobby
