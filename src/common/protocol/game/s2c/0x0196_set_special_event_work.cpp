#include "protocol/game/s2c/0x0196_set_special_event_work.h"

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

inline constexpr std::size_t kSetSpecialEventWorkPayloadSize = 0x18;

} // namespace

std::optional<SubPacket> BuildSetSpecialEventWorkPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSetSpecialEventWorkPayloadSize);
    if (!payload.WriteUInt16(0) || !payload.WriteUInt16(kSetSpecialEventWorkBombFestival))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetSpecialEventWork,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
