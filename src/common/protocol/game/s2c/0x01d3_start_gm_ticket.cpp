#include "protocol/game/s2c/0x01d3_start_gm_ticket.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildStartGMTicketPacket(
    std::uint32_t sourceActorId,
    bool          startGm,
    std::uint32_t timestamp)
{
    ByteWriter payload(kStartGmTicketPayloadSize);
    if (!payload.WriteUInt8(startGm ? 1 : 0))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::StartGMTicket,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

} // namespace bahamut::protocol::map
