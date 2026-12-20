#include "protocol/game/s2c/0x01da_retainer_result_end.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

std::optional<SubPacket> BuildRetainerResultEndPacket(
    std::uint32_t sourceActorId,
    bool          isSuccess,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kRetainerResultEndPayloadSize, 0);
    payload[kRetainerResultEndSuccessOffset] = isSuccess ? 1 : 0;

    return MakeMapServerPacket(
        MapServerOpcode::RetainerResultEnd,
        sourceActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
