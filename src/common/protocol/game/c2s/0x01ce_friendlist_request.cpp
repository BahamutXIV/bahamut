#include "protocol/game/c2s/0x01ce_friendlist_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

bool FriendlistRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

FriendlistRequestPacketParseResult ParseFriendlistRequestPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::FriendlistRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kFriendlistRequestPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> num1 = reader.ReadUInt32();
    std::optional<std::uint32_t> num2 = reader.ReadUInt32();
    if (!num1.has_value() || !num2.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { FriendlistRequestPacket{ *num1, *num2 }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
