#include "protocol/game/s2c/0x00ce_set_actor_position.h"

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

inline constexpr std::size_t kSetActorPositionPayloadSize = 0x28;
inline constexpr std::size_t kSetActorPositionFlagsOffset = 0x24;

} // namespace

std::optional<SubPacket> BuildSetActorPositionPacket(
    std::uint32_t sourceActorId,
    std::uint32_t actorId,
    float         x,
    float         y,
    float         z,
    float         rotation,
    std::uint16_t spawnType,
    bool          isZoningPlayer,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSetActorPositionPayloadSize);
    if (!payload.WriteUInt32(0) || !payload.WriteUInt32(actorId) || !payload.WriteFloat32(x) || !payload.WriteFloat32(y) || !payload.WriteFloat32(z) || !payload.WriteFloat32(rotation) || !WriteZeroBytes(payload, kSetActorPositionFlagsOffset - payload.Size()) || !payload.WriteUInt16(spawnType) || !payload.WriteUInt16(isZoningPlayer ? 1 : 0))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetActorPosition,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
