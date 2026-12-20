// opcodes: 0x014d,0x014e,0x014f,0x0150,0x0151
#include "protocol/game/s2c/linked_item_list.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/item_records.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::EncodeLinkedItemRecord;
using support::MakeMapServerPacket;
using support::PadPayload;

namespace
{

inline constexpr std::size_t kLinkedItemListX01PayloadSize = 0x08;
inline constexpr std::size_t kLinkedItemListX08CountOffset = 0x30;
inline constexpr std::size_t kLinkedItemListX08PayloadSize = 0x38;
inline constexpr std::size_t kLinkedItemListX16PayloadSize = 0x60;
inline constexpr std::size_t kLinkedItemListX32PayloadSize = 0xC0;
inline constexpr std::size_t kLinkedItemListX64PayloadSize = 0x180;

[[nodiscard]] std::optional<SubPacket> BuildLinkedItemListPacket(
    MapServerOpcode                       opcode,
    std::uint32_t                         sourceActorId,
    std::span<const LinkedItemPacketData> items,
    std::size_t                           maxItemCount,
    std::size_t                           payloadSize,
    std::uint32_t                         timestamp,
    bool                                  writesItemCount)
{
    if (items.empty() || items.size() > maxItemCount)
    {
        return std::nullopt;
    }

    ByteWriter writer(payloadSize);
    for (const LinkedItemPacketData& item : items)
    {
        std::optional<std::vector<std::uint8_t>> itemRecord = EncodeLinkedItemRecord(item);
        if (!itemRecord.has_value() || !writer.WriteBytes(*itemRecord))
        {
            return std::nullopt;
        }
    }

    if (writesItemCount)
    {
        if (writer.Size() > kLinkedItemListX08CountOffset)
        {
            return std::nullopt;
        }

        const std::vector<std::uint8_t> zeroPadding(kLinkedItemListX08CountOffset - writer.Size(), 0);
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

std::optional<SubPacket> BuildLinkedItemListX01Packet(
    std::uint32_t               sourceActorId,
    const LinkedItemPacketData& item,
    std::uint32_t               timestamp)
{
    std::optional<std::vector<std::uint8_t>> itemRecord = EncodeLinkedItemRecord(item);
    if (!itemRecord.has_value())
    {
        return std::nullopt;
    }

    ByteWriter writer(kLinkedItemListX01PayloadSize);
    if (!writer.WriteBytes(*itemRecord))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::LinkedItemListX01,
                               sourceActorId,
                               PadPayload(writer),
                               timestamp);
}

std::optional<SubPacket> BuildLinkedItemListX08Packet(
    std::uint32_t                         sourceActorId,
    std::span<const LinkedItemPacketData> items,
    std::uint32_t                         timestamp)
{
    return BuildLinkedItemListPacket(
        MapServerOpcode::LinkedItemListX08,
        sourceActorId,
        items,
        8,
        kLinkedItemListX08PayloadSize,
        timestamp,
        true);
}

std::optional<SubPacket> BuildLinkedItemListX16Packet(
    std::uint32_t                         sourceActorId,
    std::span<const LinkedItemPacketData> items,
    std::uint32_t                         timestamp)
{
    return BuildLinkedItemListPacket(
        MapServerOpcode::LinkedItemListX16,
        sourceActorId,
        items,
        16,
        kLinkedItemListX16PayloadSize,
        timestamp,
        false);
}

std::optional<SubPacket> BuildLinkedItemListX32Packet(
    std::uint32_t                         sourceActorId,
    std::span<const LinkedItemPacketData> items,
    std::uint32_t                         timestamp)
{
    return BuildLinkedItemListPacket(
        MapServerOpcode::LinkedItemListX32,
        sourceActorId,
        items,
        32,
        kLinkedItemListX32PayloadSize,
        timestamp,
        false);
}

std::optional<SubPacket> BuildLinkedItemListX64Packet(
    std::uint32_t                         sourceActorId,
    std::span<const LinkedItemPacketData> items,
    std::uint32_t                         timestamp)
{
    return BuildLinkedItemListPacket(
        MapServerOpcode::LinkedItemListX64,
        sourceActorId,
        items,
        64,
        kLinkedItemListX64PayloadSize,
        timestamp,
        false);
}

} // namespace bahamut::protocol::map
