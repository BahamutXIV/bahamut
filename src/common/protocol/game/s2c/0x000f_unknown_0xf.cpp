#include "protocol/game/s2c/0x000f_unknown_0xf.h"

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

inline constexpr std::size_t kUnknown0xFPayloadSize = 0x18;

} // namespace

std::optional<SubPacket> BuildUnknown0xFPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kUnknown0xFPayloadSize);
    return MakeMapServerPacket(
        MapServerOpcode::Unknown0xF,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
