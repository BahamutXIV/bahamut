#include "protocol/game/s2c/0x0002_unknown_0x02.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildUnknown0x02Packet(
    std::uint32_t playerActorId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kUnknown0x02PacketPayloadSize);
    while (payload.Size() < kUnknown0x02PlayerActorIdOffset)
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }

    if (!payload.WriteUInt32(playerActorId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::Unknown0x02,
                               playerActorId,
                               PadPayload(payload),
                               timestamp);
}

} // namespace bahamut::protocol::map
