#include "protocol/game/s2c/0x0177_set_actor_status.h"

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

inline constexpr std::size_t kSetActorStatusPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildSetActorStatusPacket(
    std::uint32_t sourceActorId,
    std::uint16_t index,
    std::uint16_t statusCode,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSetActorStatusPayloadSize);
    if (!payload.WriteUInt16(index) || !payload.WriteUInt16(statusCode))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetActorStatus,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
