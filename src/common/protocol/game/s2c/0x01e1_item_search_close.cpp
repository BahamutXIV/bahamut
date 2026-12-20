#include "protocol/game/s2c/0x01e1_item_search_close.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeZeroPayloadMapServerPacket;

std::optional<SubPacket> BuildItemSearchClosePacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    return MakeZeroPayloadMapServerPacket(
        MapServerOpcode::ItemSearchClose,
        sourceActorId,
        kItemSearchClosePayloadSize,
        timestamp);
}

} // namespace bahamut::protocol::map
