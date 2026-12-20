#include "protocol/game/s2c/0x0195_set_enmity_indicator.h"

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

std::optional<SubPacket> BuildSetEnmityIndicatorPacket(
    std::uint32_t bnpcActorId,
    std::uint32_t targetActorId,
    std::uint16_t enmityAmount,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSetEnmityIndicatorPayloadSize);
    if (!payload.WriteUInt32(targetActorId) || !payload.WriteUInt16(enmityAmount))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetEnmityIndicator,
        bnpcActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
