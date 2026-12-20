#pragma once

#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/sub_packet.h"

namespace bahamut::protocol::map
{

[[nodiscard]] AddRemoveSocialPacketParseResult ParseRemoveFriendlistPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
