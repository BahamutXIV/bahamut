#include "protocol/game/c2s/0x0007_zone_in_complete.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <bit>

namespace bahamut::protocol::map
{
namespace
{

inline constexpr std::size_t kZoneInCompletePayloadSize = 0x08;

} // namespace

bool ZoneInCompletePacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

ZoneInCompletePacketParseResult ParseZoneInCompletePacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::ZoneInComplete))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() != kZoneInCompletePayloadSize)
    {
        return {
            std::nullopt,
            subPacket.payload.size() < kZoneInCompletePayloadSize
                ? PacketParseError::Incomplete
                : PacketParseError::InvalidPayload
        };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> timestamp    = reader.ReadUInt32();
    std::optional<std::uint32_t> arrivalValue = reader.ReadUInt32();
    if (!timestamp.has_value() || !arrivalValue.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { ZoneInCompletePacket{ *timestamp, std::bit_cast<std::int32_t>(*arrivalValue) }, PacketParseError::None };
}

std::optional<SubPacket> BuildZoneInCompletePacket(
    std::uint32_t sessionId,
    std::uint32_t payloadTimestamp,
    std::int32_t  payloadArrivalValue,
    std::uint32_t timestamp)
{
    ByteWriter payload(kZoneInCompletePayloadSize);
    if (!payload.WriteUInt32(payloadTimestamp) || !payload.WriteUInt32(std::bit_cast<std::uint32_t>(payloadArrivalValue)))
    {
        return std::nullopt;
    }

    std::optional<SubPacket> packet = MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(MapClientOpcode::ZoneInComplete),
        sessionId,
        payload.Bytes(),
        timestamp);
    if (packet.has_value())
    {
        packet->header.targetId = sessionId;
    }

    return packet;
}

} // namespace bahamut::protocol::map
