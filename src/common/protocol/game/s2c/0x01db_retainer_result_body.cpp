#include "protocol/game/s2c/0x01db_retainer_result_body.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeZeroPayloadMapServerPacket;

std::optional<SubPacket> BuildRetainerResultBodyPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    return MakeZeroPayloadMapServerPacket(
        MapServerOpcode::RetainerResultBody,
        sourceActorId,
        kRetainerResultBodyPayloadSize,
        timestamp);
}

} // namespace bahamut::protocol::map
