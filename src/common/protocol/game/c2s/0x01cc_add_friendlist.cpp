#include "protocol/game/c2s/0x01cc_add_friendlist.h"

#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

AddRemoveSocialPacketParseResult ParseAddFriendlistPacket(const SubPacket& subPacket)
{
    return ParseAddRemoveSocialPacket(subPacket, MapClientOpcode::AddFriendlist);
}

} // namespace bahamut::protocol::map
