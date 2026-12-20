#include "protocol/game/s2c/0x00e1_unknown_0xe1.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <cstddef>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

namespace
{

inline constexpr std::size_t kUnknown0xE1PayloadSize = 0x10;

} // namespace

std::optional<SubPacket> BuildUnknown0xE1Packet(
    std::uint32_t sourceActorId,
    std::uint32_t value,
    std::uint32_t targetActorId,
    std::uint32_t control,
    std::uint32_t timestamp)
{
    ByteWriter payload(kUnknown0xE1PayloadSize);
    if (!payload.WriteUInt32(value) || !payload.WriteUInt32(targetActorId) ||
        !payload.WriteUInt32(control))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::Unknown0xE1,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
