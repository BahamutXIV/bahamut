// opcodes: 0x0008,0x0009,0x000a,0x000b
#include "protocol/game/s2c/mass_delete_actor.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

namespace
{

[[nodiscard]] std::optional<SubPacket> BuildMassDeleteActorBodyPacket(
    MapServerOpcode                opcode,
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> exemptActorIds,
    std::size_t                    capacity,
    std::size_t                    payloadSize,
    std::size_t                    actorsOffset,
    bool                           writesCount,
    std::uint32_t                  timestamp)
{
    const std::size_t count = std::min(exemptActorIds.size(), capacity);
    ByteWriter        writer(payloadSize);
    if (writesCount)
    {
        if (!writer.WriteUInt32(static_cast<std::uint32_t>(count)))
        {
            return std::nullopt;
        }
    }

    for (std::size_t index = 0; index < count; ++index)
    {
        if (!writer.WriteUInt32(exemptActorIds[index]))
        {
            return std::nullopt;
        }
    }

    (void)actorsOffset;
    return MakeMapServerPacket(opcode, sourceActorId, PadPayload(writer), timestamp);
}

} // namespace

std::optional<SubPacket> BuildMassDeleteActorX11Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> exemptActorIds,
    std::uint32_t                  timestamp)
{
    return BuildMassDeleteActorBodyPacket(
        MapServerOpcode::MassDeleteActorX11,
        sourceActorId,
        exemptActorIds,
        kMassDeleteActorX11Capacity,
        kMassDeleteActorX11PayloadSize,
        kMassDeleteActorX11ActorsOffset,
        true,
        timestamp);
}

std::optional<SubPacket> BuildMassDeleteActorX16Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> exemptActorIds,
    std::uint32_t                  timestamp)
{
    return BuildMassDeleteActorBodyPacket(
        MapServerOpcode::MassDeleteActorX16,
        sourceActorId,
        exemptActorIds,
        kMassDeleteActorX16Capacity,
        kMassDeleteActorX16PayloadSize,
        0,
        false,
        timestamp);
}

std::optional<SubPacket> BuildMassDeleteActorX32Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> exemptActorIds,
    std::uint32_t                  timestamp)
{
    return BuildMassDeleteActorBodyPacket(
        MapServerOpcode::MassDeleteActorX32,
        sourceActorId,
        exemptActorIds,
        kMassDeleteActorX32Capacity,
        kMassDeleteActorX32PayloadSize,
        0,
        false,
        timestamp);
}

std::optional<SubPacket> BuildMassDeleteActorX64Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> exemptActorIds,
    std::uint32_t                  timestamp)
{
    return BuildMassDeleteActorBodyPacket(
        MapServerOpcode::MassDeleteActorX64,
        sourceActorId,
        exemptActorIds,
        kMassDeleteActorX64Capacity,
        kMassDeleteActorX64PayloadSize,
        0,
        false,
        timestamp);
}

} // namespace bahamut::protocol::map
