#include "protocol/game/s2c/0x01d9_item_search_results_end.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeZeroPayloadMapServerPacket;

std::optional<SubPacket> BuildItemSearchResultsEndPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    return MakeZeroPayloadMapServerPacket(
        MapServerOpcode::ItemSearchResultsEnd,
        sourceActorId,
        kItemSearchResultsEndPayloadSize,
        timestamp);
}

} // namespace bahamut::protocol::map
