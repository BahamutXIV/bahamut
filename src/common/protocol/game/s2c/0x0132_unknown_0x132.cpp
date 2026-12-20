#include "protocol/game/s2c/0x0132_unknown_0x132.h"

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

inline constexpr std::size_t kUnknown0x132PayloadSize   = 0x28;
inline constexpr std::size_t kUnknown0x132FunctionLimit = 0x20;

} // namespace

std::optional<SubPacket> BuildUnknown0x132Packet(
    std::uint32_t    sourceActorId,
    std::uint16_t    number,
    std::string_view function,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kUnknown0x132PayloadSize);
    if (!payload.WriteUInt16(number) || !WriteAsciiLimited(payload, function, kUnknown0x132FunctionLimit))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::Unknown0x132,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
