#include "protocol/game/s2c/0x00d3_set_actor_target_animated.h"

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

std::optional<SubPacket> BuildSetActorTargetAnimatedPacket(
    std::uint32_t sourceActorId,
    std::uint32_t targetId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallActorPayloadSize);
    if (!payload.WriteUInt64(static_cast<std::uint64_t>(targetId)))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetActorTargetAnimated,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
