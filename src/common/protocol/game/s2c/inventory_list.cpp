// opcodes: 0x0148,0x0149,0x014a,0x014b,0x014c
#include "protocol/game/s2c/inventory_list.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

using support::EncodeInventoryItemRecord;
using support::MakeMapServerPacket;
using support::PadPayload;

namespace
{

inline constexpr std::size_t kInventoryListX08CountOffset = 0x380;
inline constexpr std::size_t kInventoryListX08PayloadSize = 0x388;
inline constexpr std::size_t kInventoryListX16PayloadSize = 0x700;
inline constexpr std::size_t kInventoryListX32PayloadSize = 0xE00;
inline constexpr std::size_t kInventoryListX64PayloadSize = 0x1C00;

[[nodiscard]] std::optional<SubPacket> BuildInventoryListPacket(
    MapServerOpcode                          opcode,
    std::uint32_t                            sourceActorId,
    std::span<const InventoryItemPacketData> items,
    std::size_t                              maxItemCount,
    std::size_t                              payloadSize,
    std::uint32_t                            timestamp,
    bool                                     writesItemCount)
{
    if (items.empty() || items.size() > maxItemCount)
    {
        return std::nullopt;
    }

    ByteWriter writer(payloadSize);
    for (const InventoryItemPacketData& item : items)
    {
        std::optional<std::vector<std::uint8_t>> itemRecord = EncodeInventoryItemRecord(item);
        if (!itemRecord.has_value() || !writer.WriteBytes(*itemRecord))
        {
            return std::nullopt;
        }
    }

    if (writesItemCount)
    {
        if (writer.Size() > kInventoryListX08CountOffset)
        {
            return std::nullopt;
        }

        const std::vector<std::uint8_t> zeroPadding(kInventoryListX08CountOffset - writer.Size(), 0);
        if (!writer.WriteBytes(zeroPadding) || !writer.WriteUInt32(static_cast<std::uint32_t>(items.size())))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(opcode,
                               sourceActorId,
                               PadPayload(writer),
                               timestamp);
}

} // namespace

std::optional<SubPacket> BuildInventoryListX01Packet(
    std::uint32_t                  sourceActorId,
    const InventoryItemPacketData& item,
    std::uint32_t                  timestamp)
{
    std::optional<std::vector<std::uint8_t>> payload = EncodeInventoryItemRecord(item);
    if (!payload.has_value())
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::InventoryListX01,
                               sourceActorId,
                               *payload,
                               timestamp);
}

std::optional<SubPacket> BuildInventoryListX08Packet(
    std::uint32_t                            sourceActorId,
    std::span<const InventoryItemPacketData> items,
    std::uint32_t                            timestamp)
{
    return BuildInventoryListPacket(
        MapServerOpcode::InventoryListX08,
        sourceActorId,
        items,
        8,
        kInventoryListX08PayloadSize,
        timestamp,
        true);
}

std::optional<SubPacket> BuildInventoryListX16Packet(
    std::uint32_t                            sourceActorId,
    std::span<const InventoryItemPacketData> items,
    std::uint32_t                            timestamp)
{
    return BuildInventoryListPacket(
        MapServerOpcode::InventoryListX16,
        sourceActorId,
        items,
        16,
        kInventoryListX16PayloadSize,
        timestamp,
        false);
}

std::optional<SubPacket> BuildInventoryListX32Packet(
    std::uint32_t                            sourceActorId,
    std::span<const InventoryItemPacketData> items,
    std::uint32_t                            timestamp)
{
    return BuildInventoryListPacket(
        MapServerOpcode::InventoryListX32,
        sourceActorId,
        items,
        32,
        kInventoryListX32PayloadSize,
        timestamp,
        false);
}

std::optional<SubPacket> BuildInventoryListX64Packet(
    std::uint32_t                            sourceActorId,
    std::span<const InventoryItemPacketData> items,
    std::uint32_t                            timestamp)
{
    return BuildInventoryListPacket(
        MapServerOpcode::InventoryListX64,
        sourceActorId,
        items,
        64,
        kInventoryListX64PayloadSize,
        timestamp,
        false);
}

} // namespace bahamut::protocol::map
