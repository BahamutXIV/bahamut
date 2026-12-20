#include "protocol/game/s2c/0x00e2_unknown_0xe2.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

namespace
{

inline constexpr std::size_t kSmallZoneInPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildUnknown0xE2Packet(
    std::uint32_t playerActorId,
    std::uint8_t  value,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallZoneInPayloadSize);
    if (!payload.WriteUInt8(value))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::Unknown0xE2,
        playerActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
