#include "protocol/game/s2c/0x012e_set_talk_event_condition.h"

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

inline constexpr std::uint8_t kTalkEventConditionPriority = 4;

} // namespace

std::optional<SubPacket> BuildSetTalkEventConditionPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    bool             nonBlocking,
    std::uint32_t    timestamp)
{
    return BuildSetTalkEventConditionPacket(
        sourceActorId,
        conditionName,
        kTalkEventConditionPriority,
        nonBlocking ? 1 : 0,
        timestamp);
}

std::optional<SubPacket> BuildSetTalkEventConditionPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    std::uint8_t     priority,
    std::uint8_t     nonBlocking,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kEventConditionPayloadSize);
    if (!payload.WriteUInt8(priority) || !payload.WriteUInt8(nonBlocking) || !WriteAsciiLimitedToRemaining(payload, conditionName, kEventConditionNameLimit))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetTalkEventCondition,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
