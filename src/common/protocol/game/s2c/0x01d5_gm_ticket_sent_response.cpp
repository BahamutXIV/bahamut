#include "protocol/game/s2c/0x01d5_gm_ticket_sent_response.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildGMTicketSentResponsePacket(
    std::uint32_t sourceActorId,
    bool          wasSent,
    std::uint32_t timestamp)
{
    ByteWriter payload(kGmTicketSentResponsePayloadSize);
    if (!payload.WriteUInt8(wasSent ? 1 : 0))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::GMTicketSentResponse,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

} // namespace bahamut::protocol::map
