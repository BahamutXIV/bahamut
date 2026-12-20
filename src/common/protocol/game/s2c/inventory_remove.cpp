// opcodes: 0x0152,0x0153,0x0154,0x0155,0x0156
#include "protocol/game/s2c/inventory_remove.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::WriteUInt16At;

namespace
{

[[nodiscard]] std::optional<SubPacket> BuildInventoryRemovePacket(
    MapServerOpcode                opcode,
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> slots,
    std::size_t                    offset,
    std::size_t                    capacity,
    std::size_t                    payloadSize,
    bool                           writesItemCount,
    std::uint32_t                  timestamp)
{
    std::vector<std::uint8_t> payload(payloadSize, 0);
    const std::size_t         count = offset < slots.size()
                                          ? std::min(slots.size() - offset, capacity)
                                          : 0;

    for (std::size_t index = 0; index < count; ++index)
    {
        if (!WriteUInt16At(
                payload,
                index * kInventoryRemoveSlotRecordSize,
                slots[offset + index]))
        {
            return std::nullopt;
        }
    }

    if (writesItemCount)
    {
        payload[kInventoryRemoveX08CountOffset] = static_cast<std::uint8_t>(count);
    }

    return MakeMapServerPacket(opcode, sourceActorId, std::move(payload), timestamp);
}

} // namespace

std::optional<SubPacket> BuildInventoryRemoveX01Packet(
    std::uint32_t sourceActorId,
    std::uint16_t slot,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kInventoryRemoveX01PayloadSize, 0);
    if (!WriteUInt16At(payload, 0, slot))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::InventoryRemoveX01, sourceActorId, payload, timestamp);
}

std::optional<SubPacket> BuildInventoryRemoveX08Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> slots,
    std::size_t                    offset,
    std::uint32_t                  timestamp)
{
    return BuildInventoryRemovePacket(
        MapServerOpcode::InventoryRemoveX08,
        sourceActorId,
        slots,
        offset,
        kInventoryRemoveX08Capacity,
        kInventoryRemoveX08PayloadSize,
        true,
        timestamp);
}

std::optional<SubPacket> BuildInventoryRemoveX16Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> slots,
    std::size_t                    offset,
    std::uint32_t                  timestamp)
{
    return BuildInventoryRemovePacket(
        MapServerOpcode::InventoryRemoveX16,
        sourceActorId,
        slots,
        offset,
        kInventoryRemoveX16Capacity,
        kInventoryRemoveX16PayloadSize,
        false,
        timestamp);
}

std::optional<SubPacket> BuildInventoryRemoveX32Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> slots,
    std::size_t                    offset,
    std::uint32_t                  timestamp)
{
    return BuildInventoryRemovePacket(
        MapServerOpcode::InventoryRemoveX32,
        sourceActorId,
        slots,
        offset,
        kInventoryRemoveX32Capacity,
        kInventoryRemoveX32PayloadSize,
        false,
        timestamp);
}

std::optional<SubPacket> BuildInventoryRemoveX64Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> slots,
    std::size_t                    offset,
    std::uint32_t                  timestamp)
{
    return BuildInventoryRemovePacket(
        MapServerOpcode::InventoryRemoveX64,
        sourceActorId,
        slots,
        offset,
        kInventoryRemoveX64Capacity,
        kInventoryRemoveX64PayloadSize,
        false,
        timestamp);
}

} // namespace bahamut::protocol::map
