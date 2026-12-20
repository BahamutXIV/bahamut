#include "protocol/game/c2s/0x01cb_blacklist_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <cstdint>

namespace bahamut::protocol::map
{

bool BlacklistRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

BlacklistRequestPacketParseResult ParseBlacklistRequestPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::BlacklistRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    BlacklistRequestPacket packet;
    if (subPacket.payload.size() >= sizeof(std::uint32_t))
    {
        ByteReader                   reader(subPacket.payload);
        std::optional<std::uint32_t> offset = reader.ReadUInt32();
        if (offset.has_value())
        {
            packet.offset = *offset;
        }
    }

    return { packet, PacketParseError::None };
}

} // namespace bahamut::protocol::map
