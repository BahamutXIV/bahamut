#include "protocol/game/s2c/0x01dc_retainer_result_update.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeZeroPayloadMapServerPacket;

std::optional<SubPacket> BuildRetainerResultUpdatePacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    return MakeZeroPayloadMapServerPacket(
        MapServerOpcode::RetainerResultUpdate,
        sourceActorId,
        kRetainerResultUpdatePayloadSize,
        timestamp);
}

} // namespace bahamut::protocol::map
