#include "protocol/game/c2s/0x01cd_remove_friendlist.h"

#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

AddRemoveSocialPacketParseResult ParseRemoveFriendlistPacket(const SubPacket& subPacket)
{
    return ParseAddRemoveSocialPacket(subPacket, MapClientOpcode::RemoveFriendlist);
}

} // namespace bahamut::protocol::map
