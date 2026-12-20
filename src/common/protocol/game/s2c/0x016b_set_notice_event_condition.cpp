#include "protocol/game/s2c/0x016b_set_notice_event_condition.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <cstddef>
#include <string_view>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimitedToRemaining;
using support::WriteUInt16At;
using support::WriteUInt32At;
using support::WriteUInt8At;
using support::WriteZeroBytes;

namespace
{

inline constexpr std::size_t kEventConditionPayloadSize = 0x28;

} // namespace

std::optional<SubPacket> BuildSetNoticeEventConditionPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    std::uint8_t     unknown1,
    std::uint8_t     unknown2,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kEventConditionPayloadSize);
    if (!payload.WriteUInt8(unknown1) || !payload.WriteUInt8(unknown2) || !WriteAsciiLimitedToRemaining(payload, conditionName, kEventConditionNameLimit))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetNoticeEventCondition,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
