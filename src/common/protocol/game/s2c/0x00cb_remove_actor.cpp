#include "protocol/game/s2c/0x00cb_remove_actor.h"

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

std::optional<SubPacket> BuildRemoveActorPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallActorPayloadSize);
    if (!payload.WriteUInt32(sourceActorId))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::RemoveActor,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

std::optional<SubPacket> BuildRemoveActorRetailPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    return MakeMapServerPacket(
        MapServerOpcode::RemoveActor,
        sourceActorId,
        std::vector<std::uint8_t>(kSmallActorPayloadSize, 0),
        timestamp);
}

} // namespace bahamut::protocol::map
