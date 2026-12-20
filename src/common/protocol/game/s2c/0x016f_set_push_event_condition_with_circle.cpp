#include "protocol/game/s2c/0x016f_set_push_event_condition_with_circle.h"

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

inline constexpr std::size_t kPushCircleEventConditionPayloadSize = 0x38;

inline constexpr std::uint8_t kPushConditionOutwardsFlag = 0x11;
inline constexpr std::uint8_t kPushConditionInwardsFlag  = 0x01;

inline constexpr std::uint32_t kPushCircleUnknown = 0x44533088;
// Blocking push condition type, from retail condition samples whose +0x12 is 0.
// xivl-opcodes:data/vendor/captures/payload_samples.json
inline constexpr std::uint8_t kPushCircleBlockType = 3;

} // namespace

std::optional<SubPacket> BuildSetPushEventConditionWithCirclePacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    float            radius,
    float            height,
    bool             outwards,
    bool             silent,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kPushCircleEventConditionPayloadSize);
    if (!payload.WriteFloat32(radius) || !payload.WriteUInt32(kPushCircleUnknown) || !payload.WriteFloat32(height) || !WriteZeroBytes(payload, 4) || !payload.WriteUInt8(outwards ? kPushConditionOutwardsFlag : kPushConditionInwardsFlag) || !payload.WriteUInt8(silent ? 0 : kPushCircleBlockType) || !payload.WriteUInt8(silent ? 1 : 0) || !WriteAsciiLimitedToRemaining(payload, conditionName, kEventConditionNameLimit))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetPushEventConditionWithCircle,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
