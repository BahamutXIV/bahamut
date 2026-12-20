#include "protocol/game/support/item_records.h"

#include "protocol/game/s2c/inventory_list.h"
#include "protocol/game/s2c/linked_item_list.h"
#include "protocol/game/support/wire_util.h"

namespace bahamut::protocol::game::support
{

bool WriteInventoryItemModifier(
    protocol::ByteWriter&                  writer,
    const InventoryItemModifierPacketData& modifiers)
{
    return writer.WriteUInt32(modifiers.durability) && writer.WriteUInt16(modifiers.use) && writer.WriteUInt32(modifiers.materiaId) && writer.WriteUInt32(modifiers.materiaLife) && writer.WriteUInt8(modifiers.mainQuality) && writer.WriteUInt8(modifiers.subQuality[0]) && writer.WriteUInt8(modifiers.subQuality[1]) && writer.WriteUInt8(modifiers.subQuality[2]) && writer.WriteUInt32(modifiers.polish) && writer.WriteUInt32(modifiers.param1) && writer.WriteUInt32(modifiers.param2) && writer.WriteUInt32(modifiers.param3) && writer.WriteUInt16(modifiers.spiritbind) && writer.WriteUInt8(modifiers.materiaType[0]) && writer.WriteUInt8(modifiers.materiaType[1]) && writer.WriteUInt8(modifiers.materiaType[2]) && writer.WriteUInt8(modifiers.materiaType[3]) && writer.WriteUInt8(modifiers.materiaType[4]) && writer.WriteUInt8(modifiers.materiaGrade[0]) && writer.WriteUInt8(modifiers.materiaGrade[1]) && writer.WriteUInt8(modifiers.materiaGrade[2]) && writer.WriteUInt8(modifiers.materiaGrade[3]) && writer.WriteUInt8(modifiers.materiaGrade[4]);
}

std::optional<std::vector<std::uint8_t>> EncodeInventoryItemRecord(
    const bahamut::protocol::map::InventoryItemPacketData& item)
{
    protocol::ByteWriter writer(protocol::map::kInventoryItemRecordSize);
    if (!writer.WriteUInt64(item.serverItemId) || !writer.WriteUInt32(item.quantity) || !writer.WriteUInt32(item.itemId) || !writer.WriteUInt16(item.slot) || !writer.WriteUInt8(item.dealingValue) || !writer.WriteUInt8(item.dealingMode) || !writer.WriteUInt32(item.dealingAttached1) || !writer.WriteUInt32(item.dealingAttached2) || !writer.WriteUInt32(item.dealingAttached3) || !writer.WriteBytes(item.tags) || !writer.WriteBytes(item.tagValues) || !writer.WriteUInt8(item.quality))
    {
        return std::nullopt;
    }

    if (item.modifiers.has_value())
    {
        if (!writer.WriteUInt8(1) || !WriteInventoryItemModifier(writer, *item.modifiers))
        {
            return std::nullopt;
        }
    }

    return PadPayload(writer);
}

std::optional<std::vector<std::uint8_t>> EncodeLinkedItemRecord(
    const bahamut::protocol::map::LinkedItemPacketData& item)
{
    protocol::ByteWriter writer(protocol::map::kLinkedItemRecordSize);
    if (!writer.WriteUInt16(item.linkedSlot) || !writer.WriteUInt16(item.sourceSlot) || !writer.WriteUInt16(item.sourcePackageId))
    {
        return std::nullopt;
    }

    return PadPayload(writer);
}

} // namespace bahamut::protocol::game::support
