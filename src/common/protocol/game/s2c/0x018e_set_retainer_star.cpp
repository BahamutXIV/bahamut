#include "protocol/game/s2c/0x018e_set_retainer_star.h"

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

inline constexpr std::size_t kSetRetainerStarPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildSetRetainerStarPacket(
    std::uint32_t actorId,
    bool          starred,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSetRetainerStarPayloadSize);
    if (!payload.WriteUInt32(starred ? 1U : 0U))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetRetainerStar,
        actorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
