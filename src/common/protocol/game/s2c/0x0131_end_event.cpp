#include "protocol/game/s2c/0x0131_end_event.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <utility>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::WriteNullTerminatedAsciiAt;
using support::WriteUInt32At;
using support::WriteUInt8At;

namespace
{

inline constexpr std::size_t kEndEventEventNameOffset = 0x09;

} // namespace

std::optional<SubPacket> BuildEndEventPacket(
    std::uint32_t    sourcePlayerActorId,
    std::uint32_t    eventOwnerActorId,
    std::string_view eventName,
    std::uint8_t     eventType,
    std::uint32_t    timestamp,
    std::uint8_t     teardownSelector)
{
    (void)eventOwnerActorId;

    std::vector<std::uint8_t> payload(kEndEventPayloadSize, 0);
    if (!WriteUInt32At(payload, 0x00, sourcePlayerActorId) || !WriteUInt32At(payload, 0x04, 0) || !WriteUInt8At(payload, 0x04, teardownSelector) || !WriteUInt8At(payload, 0x08, eventType) || !WriteNullTerminatedAsciiAt(payload, kEndEventEventNameOffset, kEndEventPayloadSize - kEndEventEventNameOffset, eventName))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::EndEvent,
        sourcePlayerActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
