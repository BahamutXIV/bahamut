#include "protocol/game/s2c/0x017b_change_shadow_actor_flag.h"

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

std::optional<SubPacket> BuildChangeShadowActorFlagPacket(
    std::uint32_t sourceActorId,
    bool          isDimmed,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallZoneInPayloadSize);
    if (!payload.WriteUInt8(isDimmed ? 1 : 0))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::ChangeShadowActorFlag,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
