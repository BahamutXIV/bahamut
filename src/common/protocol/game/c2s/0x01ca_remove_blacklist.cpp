#include "protocol/game/c2s/0x01ca_remove_blacklist.h"

#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

AddRemoveSocialPacketParseResult ParseRemoveBlacklistPacket(const SubPacket& subPacket)
{
    return ParseAddRemoveSocialPacket(subPacket, MapClientOpcode::RemoveBlacklist);
}

} // namespace bahamut::protocol::map
