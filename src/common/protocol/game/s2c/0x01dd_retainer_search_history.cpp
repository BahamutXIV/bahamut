#include "protocol/game/s2c/0x01dd_retainer_search_history.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::WriteUInt16At;

std::optional<SubPacket> BuildRetainerSearchHistoryPacket(
    std::uint32_t sourceActorId,
    std::uint8_t  count,
    bool          hasEnded,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kRetainerSearchHistoryPayloadSize, 0);
    if (!WriteUInt16At(payload, kRetainerSearchHistoryCountOffset, count))
    {
        return std::nullopt;
    }

    payload[kRetainerSearchHistoryEndedOffset] =
        hasEnded ? kRetainerSearchHistoryEndedValue : 0;

    return MakeMapServerPacket(
        MapServerOpcode::RetainerSearchHistory,
        sourceActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
