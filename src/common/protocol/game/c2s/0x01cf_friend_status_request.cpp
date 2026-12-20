#include "protocol/game/c2s/0x01cf_friend_status_request.h"

#include "protocol/opcodes.h"

#include <cstdint>

namespace bahamut::protocol::map
{

bool FriendStatusRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

FriendStatusRequestPacketParseResult ParseFriendStatusRequestPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::FriendStatusRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    return { FriendStatusRequestPacket{}, PacketParseError::None };
}

} // namespace bahamut::protocol::map
