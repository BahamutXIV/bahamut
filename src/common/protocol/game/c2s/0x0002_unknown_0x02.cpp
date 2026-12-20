#include "protocol/game/c2s/0x0002_unknown_0x02.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

bool Unknown0x02ReceivePacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

Unknown0x02ReceivePacketParseResult ParseUnknown0x02ReceivePacket(
    const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::Unknown0x02))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kUnknown0x02ReceivePayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader reader(subPacket.payload);
    if (!reader.ReadBytes(kUnknown0x02ReceiveUnknownOffset).has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    std::optional<std::uint32_t> unknown = reader.ReadUInt32();
    if (!unknown.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { Unknown0x02ReceivePacket{ *unknown }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
