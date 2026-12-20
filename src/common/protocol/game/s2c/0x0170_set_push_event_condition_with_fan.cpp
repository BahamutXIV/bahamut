#include "protocol/game/s2c/0x0170_set_push_event_condition_with_fan.h"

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

inline constexpr std::size_t kPushFanEventConditionPayloadSize = 0x40;

inline constexpr std::uint8_t kPushConditionOutwardsFlag = 0x11;
inline constexpr std::uint8_t kPushConditionInwardsFlag  = 0x01;

inline constexpr std::uint32_t kPushFanUnknown1 = 0xBFC90FDB;
inline constexpr std::uint32_t kPushFanUnknown2 = 0x3F860A92;

} // namespace

std::optional<SubPacket> BuildSetPushEventConditionWithFanPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    float            radius,
    float            height,
    bool             outwards,
    bool             silent,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kPushFanEventConditionPayloadSize);
    if (!payload.WriteFloat32(radius) || !payload.WriteUInt32(kPushFanUnknown1) || !payload.WriteUInt32(kPushFanUnknown2) || !payload.WriteUInt32(sourceActorId) || !payload.WriteFloat32(height) || !WriteZeroBytes(payload, 4) || !payload.WriteUInt8(outwards ? kPushConditionOutwardsFlag : kPushConditionInwardsFlag) || !payload.WriteUInt8(0) || !payload.WriteUInt8(silent ? 1 : 0) || !WriteAsciiLimitedToRemaining(payload, conditionName, kEventConditionNameLimit))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetPushEventConditionWithFan,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
