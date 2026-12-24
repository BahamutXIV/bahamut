#include "protocol/game/s2c/0x016c_set_emote_event_condition.h"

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
inline constexpr std::size_t kEventConditionNameOffset  = 0x04;

} // namespace

std::optional<SubPacket> BuildSetEmoteEventConditionPacket(
    std::uint32_t    sourceActorId,
    std::string_view conditionName,
    std::uint16_t    emoteId,
    std::uint8_t     unknown1,
    std::uint8_t     unknown2,
    std::uint32_t    timestamp)
{
    // The client scans the name to its NUL without a bound.
    if (conditionName.size() >= kEventConditionPayloadSize - kEventConditionNameOffset)
    {
        return std::nullopt;
    }

    ByteWriter payload(kEventConditionPayloadSize);
    // Wire layout: u8, u8, little-endian u16 emote id, then name at offset 4.
    if (!payload.WriteUInt8(unknown1) || !payload.WriteUInt8(unknown2) || !payload.WriteUInt16(emoteId) || !WriteAsciiLimitedToRemaining(payload, conditionName, kEventConditionNameLimit))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetEmoteEventCondition,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
