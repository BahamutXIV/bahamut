#include "protocol/game/s2c/0x01a7_set_player_dream.h"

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

inline constexpr std::size_t kSmallPlayerPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildSetPlayerDreamPacket(
    std::uint32_t sourceActorId,
    std::uint8_t  dreamId,
    std::uint8_t  innId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallPlayerPayloadSize);
    if (!payload.WriteUInt8(dreamId) || !payload.WriteUInt8(innId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetPlayerDream,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
