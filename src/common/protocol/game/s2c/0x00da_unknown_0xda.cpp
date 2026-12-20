#include "protocol/game/s2c/0x00da_unknown_0xda.h"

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

inline constexpr std::size_t kUnknown0xDAPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildUnknown0xDAPacket(
    std::uint32_t sourceActorId,
    std::uint32_t value,
    std::uint32_t timestamp)
{
    ByteWriter payload(kUnknown0xDAPayloadSize);
    if (!payload.WriteUInt64(static_cast<std::uint64_t>(value)))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::Unknown0xDA,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
