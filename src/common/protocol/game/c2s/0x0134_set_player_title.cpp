#include "protocol/game/c2s/0x0134_set_player_title.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>

namespace bahamut::protocol::map
{

bool SetPlayerTitleRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

SetPlayerTitleRequestPacketParseResult ParseSetPlayerTitleRequestPacket(const SubPacket& subPacket)
{
    const auto opcode = subPacket.GameOpcode();
    if (!opcode || *opcode != static_cast<std::uint16_t>(MapClientOpcode::SetPlayerTitle))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }
    if (subPacket.payload.size() < kSetPlayerTitleRequestPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                  reader(subPacket.payload);
    SetPlayerTitleRequestPacket packet;
    packet.titleId = *reader.ReadUInt32();
    std::copy_n(subPacket.payload.begin() + 4, packet.opaque.size(), packet.opaque.begin());
    return { packet, PacketParseError::None };
}

} // namespace bahamut::protocol::map
