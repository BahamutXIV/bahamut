#include "protocol/game/s2c/0x0136_set_event_status.h"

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
inline constexpr std::size_t kEventConditionNameOffset  = 0x05;

} // namespace

std::optional<SubPacket> BuildSetEventStatusPacket(
    std::uint32_t    sourceActorId,
    bool             enabled,
    std::uint8_t     type,
    std::string_view conditionName,
    std::uint32_t    timestamp)
{
    // The client scans the name to its NUL without a bound.
    if (conditionName.size() >= kEventConditionPayloadSize - kEventConditionNameOffset)
    {
        return std::nullopt;
    }

    ByteWriter payload(kEventConditionPayloadSize);
    if (!payload.WriteUInt32(enabled ? 1 : 0) || !payload.WriteUInt8(type) || !WriteAsciiLimitedToRemaining(payload, conditionName, kEventConditionNameLimit))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetEventStatus,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
