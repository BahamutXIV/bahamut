#include "protocol/game/s2c/0x0192_send_addiction_limit_message.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildSendAddictionLimitMessagePacket(
    std::uint32_t sourceActorId,
    std::uint8_t  kind,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSendAddictionLimitMessagePayloadSize);
    if (!payload.WriteUInt8(kind))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SendAddictionLimitMessage,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
