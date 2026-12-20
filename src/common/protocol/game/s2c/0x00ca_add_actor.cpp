#include "protocol/game/s2c/0x00ca_add_actor.h"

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

std::optional<SubPacket> BuildAddActorPacket(
    std::uint32_t sourceActorId,
    std::uint8_t  value,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSmallActorPayloadSize);
    if (!payload.WriteUInt8(value))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::AddActor,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
