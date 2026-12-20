#include "protocol/game/s2c/0x0005_set_map.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

namespace
{

inline constexpr std::size_t kSetMapPayloadSize = 0x10;

} // namespace

std::optional<SubPacket> BuildSetMapPacket(
    std::uint32_t playerActorId,
    std::uint32_t regionId,
    std::uint32_t zoneId,
    std::uint32_t timestamp)
{
    ByteWriter payload(kSetMapPayloadSize);
    if (!payload.WriteUInt32(regionId) || !payload.WriteUInt32(zoneId) || !payload.WriteUInt32(kSetMapFixedValue))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetMap,
        playerActorId,
        PadPayload(payload),
        timestamp);
}

bool SetMapEvidenceParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

SetMapEvidenceParseResult ParseSetMapEvidence(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapServerOpcode::SetMap))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kSetMapPayloadSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> regionValue = reader.ReadUInt32();
    std::optional<std::uint32_t> zoneId      = reader.ReadUInt32();
    std::optional<std::uint32_t> fixedValue  = reader.ReadUInt32();
    if (!regionValue.has_value() || !zoneId.has_value() || !fixedValue.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    if (*fixedValue != kSetMapFixedValue)
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    return { SetMapEvidence{ *regionValue, *zoneId }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
