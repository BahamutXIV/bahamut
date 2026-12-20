#include "protocol/game/s2c/0x01d7_item_search_results_begin.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeZeroPayloadMapServerPacket;

std::optional<SubPacket> BuildItemSearchResultsBeginPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    return MakeZeroPayloadMapServerPacket(
        MapServerOpcode::ItemSearchResultsBegin,
        sourceActorId,
        kItemSearchResultsBeginPayloadSize,
        timestamp);
}

} // namespace bahamut::protocol::map
