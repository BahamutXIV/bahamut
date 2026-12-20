#include "protocol/game/s2c/0x0175_set_push_event_condition_with_trigger_box.h"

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

inline constexpr std::size_t kPushTriggerBoxConditionNameLimit = 0x20;
inline constexpr std::size_t kPushTriggerBoxReactNameLimit     = 0x04;

inline constexpr std::size_t kPushTriggerBoxEventConditionPayloadSize = 0x40;
inline constexpr std::size_t kPushTriggerBoxReactHeaderOffset         = 0x37;

inline constexpr std::uint8_t kPushConditionOutwardsFlag = 0x11;

inline constexpr std::uint8_t kPushTriggerBoxInwardsFlag = 0x00;

inline constexpr std::uint32_t kPushTriggerBoxActorValue = 4;

} // namespace

std::optional<SubPacket> BuildSetPushEventConditionWithTriggerBoxPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    std::uint32_t    bgObj,
    std::uint32_t    layout,
    bool             outwards,
    bool             silent,
    std::string_view reactName,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kPushTriggerBoxEventConditionPayloadSize);
    if (!payload.WriteUInt32(bgObj) || !payload.WriteUInt32(layout) || !payload.WriteUInt32(kPushTriggerBoxActorValue) || !WriteZeroBytes(payload, 8) || !payload.WriteUInt8(outwards ? kPushConditionOutwardsFlag : kPushTriggerBoxInwardsFlag) || !payload.WriteUInt8(3) || !payload.WriteUInt8(silent ? 1 : 0) || !WriteAsciiLimitedToRemaining(payload, conditionName, kPushTriggerBoxConditionNameLimit) || !WriteZeroBytes(payload, kPushTriggerBoxReactHeaderOffset - payload.Size()) || !payload.WriteUInt8(0) || !WriteAsciiLimitedToRemaining(payload, reactName, kPushTriggerBoxReactNameLimit))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetPushEventConditionWithTriggerBox,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
