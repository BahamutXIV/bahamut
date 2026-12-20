#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "inventory/equipment.h"
#include "inventory/item_package.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace
{

std::optional<std::uint32_t> ReadUInt32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset + sizeof(std::uint32_t) > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt32();
}

std::optional<std::uint16_t> ReadUInt16At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset + sizeof(std::uint16_t) > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt16();
}

bahamut::map::CharacterEquipmentEntry MakeEquipmentEntry(
    std::uint16_t              equipSlot,
    std::optional<std::size_t> normalItemIndex)
{
    bahamut::map::CharacterEquipmentEntry entry;
    entry.equipSlot       = equipSlot;
    entry.serverItemId    = 5001 + equipSlot;
    entry.itemId          = 6001 + equipSlot;
    entry.normalItemIndex = normalItemIndex;
    return entry;
}

bahamut::map::CharacterEquipment MakeEquipment(std::size_t entryCount)
{
    bahamut::map::CharacterEquipment equipment;
    equipment.classId = bahamut::ClassId::Thm;
    equipment.entries.reserve(entryCount);

    for (std::size_t index = 0; index < entryCount; ++index)
    {
        equipment.entries.push_back(MakeEquipmentEntry(
            static_cast<std::uint16_t>(index),
            index));
    }

    return equipment;
}

TEST_CASE("Equipment link packet data keeps the slots and skips entries without a normal link", "[map][equipment]")
{
    bahamut::map::CharacterEquipmentEntry                       entry = MakeEquipmentEntry(10, 3);
    std::optional<bahamut::protocol::map::LinkedItemPacketData> packetData =
        bahamut::map::BuildEquipmentLinkPacketData(entry);
    bahamut::map::CharacterEquipmentEntry missingLink = MakeEquipmentEntry(11, std::nullopt);

    BAHAMUT_REQUIRE(packetData.has_value(), "equipment link packet data should build");
    BAHAMUT_REQUIRE(packetData->linkedSlot == 10, "equipment link packet data should preserve equipment slot");
    BAHAMUT_REQUIRE(packetData->sourceSlot == 3, "equipment link packet data should preserve normal inventory slot");
    BAHAMUT_REQUIRE(packetData->sourcePackageId == bahamut::map::kCharacterItemPackageNormal, "equipment link packet data should point at normal package");
    BAHAMUT_REQUIRE(!bahamut::map::BuildEquipmentLinkPacketData(missingLink).has_value(), "equipment entries without normal item links should be skipped");
}

TEST_CASE("Equipment link resolves a compacted normal slot by server item id", "[map][equipment]")
{
    bahamut::map::CharacterItemPackage normalItems;
    normalItems.packageId = bahamut::map::kCharacterItemPackageNormal;
    normalItems.items     = {
        { 6001, 6020004, 1, 1 },
        { 6002, 4100810, 1, 1 },
    };

    bahamut::map::CharacterEquipmentEntry entry;
    entry.equipSlot       = 1;
    entry.serverItemId    = 6002;
    entry.itemId          = 4100810;
    entry.normalItemIndex = 42;

    const std::optional<bahamut::protocol::map::LinkedItemPacketData> packetData =
        bahamut::map::BuildEquipmentLinkPacketData(entry, normalItems);
    BAHAMUT_REQUIRE(packetData.has_value(), "compacted equipment link should resolve by server item id");
    BAHAMUT_REQUIRE(packetData->sourceSlot == 1, "compacted equipment link should use the current normal slot");

    bahamut::map::CharacterEquipment equipment;
    equipment.entries.push_back(entry);
    const bahamut::map::EquipmentUpdatePlan plan =
        bahamut::map::BuildFullEquipmentUpdatePlan(0x100, equipment, normalItems);
    BAHAMUT_REQUIRE(plan.Succeeded(), "compacted equipment update should build");
    BAHAMUT_REQUIRE(plan.entries.size() == 3, "compacted equipment update should include one link");
    BAHAMUT_REQUIRE(ReadUInt16At(*plan.entries[1].packet, 2) == 1, "compacted equipment update should link the current normal slot");

    const std::array                        changedEntries = { entry };
    const bahamut::map::EquipmentUpdatePlan operationPlan =
        bahamut::map::BuildEquipmentChangeUpdatePlan(
            0x100,
            changedEntries,
            normalItems);
    BAHAMUT_REQUIRE(operationPlan.Succeeded(), "compacted equipment operation should build");
    BAHAMUT_REQUIRE(ReadUInt16At(*operationPlan.entries[1].packet, 2) == 1, "compacted equipment operation should link the current normal slot");
}

TEST_CASE("Empty equipment update builds the inventory set envelope", "[map][equipment]")
{
    bahamut::map::CharacterEquipment  equipment = MakeEquipment(0);
    bahamut::map::EquipmentUpdatePlan plan =
        bahamut::map::BuildFullEquipmentUpdatePlan(0x100, equipment);
    BAHAMUT_REQUIRE(plan.Succeeded(), "empty equipment update plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 2, "empty equipment update plan should emit the set envelope");

    const bahamut::protocol::SubPacket& begin        = *plan.entries[0].packet;
    const bahamut::protocol::SubPacket& end          = *plan.entries[1].packet;
    std::optional<std::uint32_t>        payloadActor = ReadUInt32At(begin, 0);
    std::optional<std::uint16_t>        capacity     = ReadUInt16At(begin, 4);
    std::optional<std::uint16_t>        packageId    = ReadUInt16At(begin, 6);

    BAHAMUT_REQUIRE(plan.entries[0].kind == bahamut::map::EquipmentUpdateEntryKind::InventorySetBeginPacket, "empty equipment should begin with set-begin");
    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::EquipmentUpdateEntryKind::InventorySetEndPacket, "empty equipment should end with set-end");
    BAHAMUT_REQUIRE(HasOpcode(begin, bahamut::protocol::MapServerOpcode::InventorySetBegin), "empty equipment should build InventorySetBegin");
    BAHAMUT_REQUIRE(HasOpcode(end, bahamut::protocol::MapServerOpcode::InventorySetEnd), "empty equipment should build InventorySetEnd");
    BAHAMUT_REQUIRE((payloadActor.has_value() && *payloadActor == 0x100), "empty equipment set-begin should write actor");
    BAHAMUT_REQUIRE((capacity.has_value() && *capacity == bahamut::map::kCharacterEquipmentCapacity), "empty equipment set-begin should write equipment capacity");
    BAHAMUT_REQUIRE((packageId.has_value() && *packageId == bahamut::map::kCharacterItemPackageEquipment), "empty equipment set-begin should write equipment package id");
}

TEST_CASE("A single equipment entry builds one linked item list packet", "[map][equipment]")
{
    bahamut::map::CharacterEquipment equipment;
    equipment.entries.push_back(MakeEquipmentEntry(10, 3));
    bahamut::map::EquipmentUpdatePlan plan =
        bahamut::map::BuildFullEquipmentUpdatePlan(0x100, equipment);
    BAHAMUT_REQUIRE(plan.Succeeded(), "single equipment update plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 3, "single equipment update plan should emit begin, link, and end");

    const bahamut::map::EquipmentUpdateEntry& listEntry     = plan.entries[1];
    const bahamut::protocol::SubPacket&       listPacket    = *listEntry.packet;
    std::optional<std::uint16_t>              linkedSlot    = ReadUInt16At(listPacket, 0);
    std::optional<std::uint16_t>              sourceSlot    = ReadUInt16At(listPacket, 2);
    std::optional<std::uint16_t>              sourcePackage = ReadUInt16At(listPacket, 4);

    BAHAMUT_REQUIRE(listEntry.kind == bahamut::map::EquipmentUpdateEntryKind::LinkedItemListPacket, "single equipment update should include a linked item list packet");
    BAHAMUT_REQUIRE(listEntry.firstSlot == 0, "single equipment update should start at first linked record");
    BAHAMUT_REQUIRE(listEntry.itemCount == 1, "single equipment update should contain one linked record");
    BAHAMUT_REQUIRE(HasOpcode(listPacket, bahamut::protocol::MapServerOpcode::LinkedItemListX01), "single equipment update should use LinkedItemListX01");
    BAHAMUT_REQUIRE((linkedSlot.has_value() && *linkedSlot == 10), "single equipment update should write equipment slot");
    BAHAMUT_REQUIRE((sourceSlot.has_value() && *sourceSlot == 3), "single equipment update should write normal inventory source slot");
    BAHAMUT_REQUIRE((sourcePackage.has_value() && *sourcePackage == bahamut::map::kCharacterItemPackageNormal), "single equipment update should write source package");
    BAHAMUT_REQUIRE(plan.entries[2].kind == bahamut::map::EquipmentUpdateEntryKind::InventorySetEndPacket, "single equipment update should end with set-end");
}

TEST_CASE("Equipment update skips an entry with no normal link", "[map][equipment]")
{
    bahamut::map::CharacterEquipment equipment;
    equipment.entries.push_back(MakeEquipmentEntry(10, std::nullopt));
    bahamut::map::EquipmentUpdatePlan plan =
        bahamut::map::BuildFullEquipmentUpdatePlan(0x100, equipment);

    BAHAMUT_REQUIRE(plan.Succeeded(), "unlinked equipment entry should not fail");
    BAHAMUT_REQUIRE(plan.entries.size() == 2, "unlinked equipment entry should emit only the set envelope");
    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::EquipmentUpdateEntryKind::InventorySetEndPacket, "unlinked equipment entry should skip linked list packets");
}

TEST_CASE("An equipment mutation sends a single slot link", "[map][equipment]")
{
    bahamut::map::CharacterEquipment  equipment      = MakeEquipment(2);
    const std::array                  changedEntries = { equipment.entries[1] };
    bahamut::map::EquipmentUpdatePlan plan =
        bahamut::map::BuildEquipmentChangeUpdatePlan(0x100, changedEntries);
    BAHAMUT_REQUIRE(plan.Succeeded(), "equipment operation plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 3, "equipment operation plan should emit begin, one link, and end");

    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[0].packet, bahamut::protocol::MapServerOpcode::InventorySetBegin), "equipment operation should begin with 0x0146");
    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[1].packet, bahamut::protocol::MapServerOpcode::LinkedItemListX01), "equipment operation should use 0x014D for one linked-slot update");
    BAHAMUT_REQUIRE(ReadUInt16At(*plan.entries[1].packet, 0) == 1, "equipment operation link should preserve the changed equipment slot");
    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[2].packet, bahamut::protocol::MapServerOpcode::InventorySetEnd), "equipment operation should end with 0x0147");
}

TEST_CASE("Unequipping an item sends an inventory remove for the equipment slot", "[map][equipment]")
{
    bahamut::map::CharacterEquipmentEntry removed;
    removed.equipSlot                                = 8;
    const std::array                  changedEntries = { removed };
    bahamut::map::EquipmentUpdatePlan plan =
        bahamut::map::BuildEquipmentChangeUpdatePlan(0x100, changedEntries);

    BAHAMUT_REQUIRE(plan.Succeeded(), "equipment removal plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 3, "equipment removal should emit one package operation");
    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[1].packet, bahamut::protocol::MapServerOpcode::InventoryRemoveX01), "equipment removal should use 0x0152");
    BAHAMUT_REQUIRE(ReadUInt16At(*plan.entries[1].packet, 0) == 8, "equipment removal should preserve the equipment slot");
}

TEST_CASE("A large equipment update sends X32 then X08 link chunks", "[map][equipment]")
{
    bahamut::map::CharacterEquipment  equipment = MakeEquipment(35);
    bahamut::map::EquipmentUpdatePlan plan =
        bahamut::map::BuildFullEquipmentUpdatePlan(0x100, equipment);
    BAHAMUT_REQUIRE(plan.Succeeded(), "large equipment update plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 4, "large equipment update plan should emit two link chunks and the envelope");

    std::optional<std::uint32_t> secondChunkCount = ReadUInt32At(*plan.entries[2].packet, 0x30);

    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[1].packet, bahamut::protocol::MapServerOpcode::LinkedItemListX32), "large equipment update should start with X32 chunk");
    BAHAMUT_REQUIRE((plan.entries[1].firstSlot == 0 && plan.entries[1].itemCount == 32), "large equipment update X32 chunk should cover first 32 links");
    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[2].packet, bahamut::protocol::MapServerOpcode::LinkedItemListX08), "large equipment update should continue with X08 chunk");
    BAHAMUT_REQUIRE((plan.entries[2].firstSlot == 32 && plan.entries[2].itemCount == 3), "large equipment update X08 chunk should cover final three links");
    BAHAMUT_REQUIRE((secondChunkCount.has_value() && *secondChunkCount == 3), "large equipment update X08 chunk should write count footer");
}

TEST_CASE("Equipment update fails for an oversized list or an invalid slot or index", "[map][equipment]")
{
    bahamut::map::CharacterEquipment oversized = MakeEquipment(bahamut::map::kCharacterEquipmentCapacity + 1);
    bahamut::map::CharacterEquipment invalidSlot;
    invalidSlot.entries.push_back(MakeEquipmentEntry(
        static_cast<std::uint16_t>(bahamut::map::kCharacterEquipmentCapacity),
        0));
    bahamut::map::CharacterEquipment invalidIndex;
    invalidIndex.entries.push_back(MakeEquipmentEntry(
        0,
        static_cast<std::size_t>(std::numeric_limits<std::uint16_t>::max()) + 1));

    bahamut::map::EquipmentUpdatePlan oversizedPlan =
        bahamut::map::BuildFullEquipmentUpdatePlan(0x100, oversized);
    bahamut::map::EquipmentUpdatePlan invalidSlotPlan =
        bahamut::map::BuildFullEquipmentUpdatePlan(0x100, invalidSlot);
    bahamut::map::EquipmentUpdatePlan invalidIndexPlan =
        bahamut::map::BuildFullEquipmentUpdatePlan(0x100, invalidIndex);

    BAHAMUT_REQUIRE(!oversizedPlan.Succeeded(), "oversized equipment update should fail");
    BAHAMUT_REQUIRE(oversizedPlan.error == bahamut::map::EquipmentUpdateError::TooManyEntries, "oversized equipment update should preserve error");
    BAHAMUT_REQUIRE(!invalidSlotPlan.Succeeded(), "invalid slot equipment update should fail");
    BAHAMUT_REQUIRE(invalidSlotPlan.error == bahamut::map::EquipmentUpdateError::InvalidEntry, "invalid slot equipment update should preserve error");
    BAHAMUT_REQUIRE(!invalidIndexPlan.Succeeded(), "invalid index equipment update should fail");
    BAHAMUT_REQUIRE(invalidIndexPlan.error == bahamut::map::EquipmentUpdateError::InvalidEntry, "invalid index equipment update should preserve error");
}

TEST_CASE("Other-player equipment sends item records in ascending equip slot order", "[map][equipment]")
{
    constexpr std::array<std::uint16_t, 13> slots = { 21, 0, 17, 1, 8, 16, 9, 10, 11, 12, 13, 14, 15 };
    constexpr std::uint32_t                 actor = 0x0F;

    bahamut::map::CharacterItemPackage normalItems;
    normalItems.packageId = bahamut::map::kCharacterItemPackageNormal;
    normalItems.items.push_back({ 9999, 1111111, 1, 1 });
    bahamut::map::CharacterEquipment equipment;
    for (const std::uint16_t slot : slots)
    {
        normalItems.items.push_back({ 7000U + slot, 8000000U + slot, 1, 1 });
        bahamut::map::CharacterEquipmentEntry entry;
        entry.equipSlot       = slot;
        entry.serverItemId    = 7000U + slot;
        entry.itemId          = 8000000U + slot;
        entry.normalItemIndex = 500;
        equipment.entries.push_back(entry);
    }
    // No matching normal item, so no record.
    bahamut::map::CharacterEquipmentEntry orphan;
    orphan.equipSlot    = 2;
    orphan.serverItemId = 42;
    orphan.itemId       = 43;
    equipment.entries.push_back(orphan);

    const auto packets =
        bahamut::map::BuildOtherPlayerEquipmentPackets(actor, equipment, normalItems);
    BAHAMUT_REQUIRE(packets.has_value(), "other-player equipment should build");
    BAHAMUT_REQUIRE(packets->size() == 6, "other-player equipment should emit begin, set begin, two lists, set end, end");

    using bahamut::protocol::MapServerOpcode;
    const auto& p = *packets;
    for (const auto& packet : p)
    {
        BAHAMUT_REQUIRE(packet.header.sourceId == actor, "other-player equipment should be owned by the examined actor");
    }
    BAHAMUT_REQUIRE((HasOpcode(p[0], MapServerOpcode::InventoryBeginChange) && p[0].payload[0] == 2), "other-player equipment should open with BeginChange and the clear flag");
    BAHAMUT_REQUIRE((HasOpcode(p[1], MapServerOpcode::InventorySetBegin) && ReadUInt16At(p[1], 4) == 0x23 && ReadUInt16At(p[1], 6) == 0x00F9), "other-player equipment should use capacity 0x23 and package 0x00F9");
    BAHAMUT_REQUIRE((HasOpcode(p[2], MapServerOpcode::InventoryListX08) && HasOpcode(p[3], MapServerOpcode::InventoryListX08)), "other-player equipment should use X08 chunks");
    BAHAMUT_REQUIRE((ReadUInt32At(p[2], 0x380) == 8 && ReadUInt32At(p[3], 0x380) == 5), "other-player equipment X08 chunks should hold 8 then 5 records");
    BAHAMUT_REQUIRE(HasOpcode(p[4], MapServerOpcode::InventorySetEnd), "other-player equipment should close the package");
    BAHAMUT_REQUIRE(HasOpcode(p[5], MapServerOpcode::InventoryEndChange), "other-player equipment should close with EndChange");

    std::vector<std::uint16_t> seenSlots;
    for (std::size_t chunk = 2; chunk < 4; ++chunk)
    {
        const std::uint32_t count = *ReadUInt32At(p[chunk], 0x380);
        for (std::uint32_t row = 0; row < count; ++row)
        {
            const std::size_t   base   = row * 0x70;
            const std::uint16_t slot   = *ReadUInt16At(p[chunk], base + 16);
            const std::uint32_t itemId = *ReadUInt32At(p[chunk], base + 12);
            BAHAMUT_REQUIRE(itemId == 8000000U + slot, "other-player equipment row should carry the real item id for its equip slot");
            seenSlots.push_back(slot);
        }
    }
    constexpr std::array<std::uint16_t, 13> sorted = { 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 21 };
    BAHAMUT_REQUIRE(std::equal(seenSlots.begin(), seenSlots.end(), sorted.begin(), sorted.end()), "other-player equipment rows should be keyed by ascending equip slot");

    bahamut::map::CharacterEquipment outOfRange;
    outOfRange.entries.push_back(MakeEquipmentEntry(0x23, 0));
    BAHAMUT_REQUIRE(!bahamut::map::BuildOtherPlayerEquipmentPackets(actor, outOfRange, normalItems).has_value(), "other-player equipment should reject an out-of-range equip slot");
}

TEST_CASE("Other-player equipment uses the live package record for a lagging item id", "[map][equipment]")
{
    constexpr std::uint32_t actor = 0x0F;

    bahamut::map::CharacterItemPackage normalItems;
    normalItems.packageId = bahamut::map::kCharacterItemPackageNormal;
    normalItems.items.push_back({ 7001, 8001, 1, 1 });

    // A cached itemId that lags the live package must not hide the worn item.
    bahamut::map::CharacterEquipment      equipment;
    bahamut::map::CharacterEquipmentEntry stale;
    stale.equipSlot    = 3;
    stale.serverItemId = 7001;
    stale.itemId       = 0;
    equipment.entries.push_back(stale);
    bahamut::map::CharacterEquipmentEntry unbound;
    unbound.equipSlot    = 4;
    unbound.serverItemId = 0;
    unbound.itemId       = 8001;
    equipment.entries.push_back(unbound);

    const auto packets =
        bahamut::map::BuildOtherPlayerEquipmentPackets(actor, equipment, normalItems);
    BAHAMUT_REQUIRE(packets.has_value(), "other-player equipment with a lagging itemId should build");
    BAHAMUT_REQUIRE(packets->size() == 5, "other-player equipment should emit begin, set begin, one record, set end, end");
    const auto& record = (*packets)[2];
    BAHAMUT_REQUIRE(HasOpcode(record, bahamut::protocol::MapServerOpcode::InventoryListX01), "a single worn item should use the X01 list");
    BAHAMUT_REQUIRE((ReadUInt32At(record, 12) == 8001 && ReadUInt16At(record, 16) == 3), "the record should carry the live item id under the worn slot");
}

} // namespace
