#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;
using support::WriteUInt16At;
using support::WriteUInt32At;
using support::WriteUInt8At;
using support::WriteZeroBytes;

namespace
{

inline constexpr std::size_t kSmallActorPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildSetActorSubStatPacket(
    std::uint32_t sourceActorId,
    ActorSubStat  subStat,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallActorPayloadSize);
    if (!payload.WriteUInt8(subStat.breakage) || !payload.WriteUInt8(subStat.chantId) || !payload.WriteUInt8(subStat.guard) || !payload.WriteUInt8(subStat.waste) || !payload.WriteUInt8(subStat.mode) || !payload.WriteUInt8(0) || !payload.WriteUInt16(subStat.motionPack))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetActorSubStat,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
