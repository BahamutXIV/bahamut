#include "protocol/game/c2s/0x0001_ping.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

bool PingPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

PingPacketParseResult ParsePingPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::Ping))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kPingPacketPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> time = reader.ReadUInt32();
    if (!time.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { PingPacket{ *time }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
