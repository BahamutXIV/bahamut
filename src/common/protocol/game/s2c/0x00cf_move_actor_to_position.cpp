#include "protocol/game/s2c/0x00cf_move_actor_to_position.h"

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

inline constexpr std::size_t kMoveActorToPositionPayloadSize    = 0x30;
inline constexpr std::size_t kMoveActorToPositionPositionOffset = 0x08;
inline constexpr std::size_t kMoveActorToPositionHoverOffset    = 0x24;

} // namespace

std::optional<SubPacket> BuildMoveActorToPositionPacket(
    std::uint32_t sourceActorId,
    float         x,
    float         y,
    float         z,
    float         rotation,
    std::uint16_t moveState,
    std::uint32_t timestamp,
    float         hoverHeight)
{
    ByteWriter payload(kMoveActorToPositionPayloadSize);
    if (!WriteZeroBytes(payload, kMoveActorToPositionPositionOffset) || !payload.WriteFloat32(x) || !payload.WriteFloat32(y) || !payload.WriteFloat32(z) || !payload.WriteFloat32(rotation) || !payload.WriteUInt16(moveState) ||
        !WriteZeroBytes(payload, kMoveActorToPositionHoverOffset - payload.Size()) || !payload.WriteFloat32(hoverHeight))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::MoveActorToPosition,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
