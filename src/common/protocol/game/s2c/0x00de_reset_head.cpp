#include "protocol/game/s2c/0x00de_reset_head.h"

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

std::optional<SubPacket> BuildResetHeadPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kResetHeadPayloadSize, 0);
    return MakeMapServerPacket(
        MapServerOpcode::ResetHead,
        sourceActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
