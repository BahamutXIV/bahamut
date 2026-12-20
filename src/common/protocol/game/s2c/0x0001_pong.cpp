#include "protocol/game/s2c/0x0001_pong.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildPongPacket(
    std::uint32_t playerActorId,
    std::uint32_t pingTime,
    std::uint32_t timestamp)
{
    ByteWriter payload(kPongPacketPayloadSize);
    if (!payload.WriteUInt32(pingTime) || !payload.WriteUInt32(kPongPacketFixedValue))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::Pong,
                               playerActorId,
                               PadPayload(payload),
                               timestamp);
}

} // namespace bahamut::protocol::map
