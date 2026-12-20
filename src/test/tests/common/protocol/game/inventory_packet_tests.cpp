#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0131_item_package_request.h"
#include "protocol/game/s2c/inventory_list.h"
#include "protocol/game/s2c/inventory_remove.h"
#include "protocol/game/s2c/linked_item_list.h"
#include "protocol/game/support/item_records.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

std::optional<bahamut::protocol::SubPacket> RoundTrip(const bahamut::protocol::SubPacket& packet)
{
    std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(packet);
    if (!bytes.has_value())
    {
        return std::nullopt;
    }

    bahamut::protocol::SubPacketParseResult parsed = bahamut::protocol::ParseSubPacket(*bytes);
    if (!parsed.Succeeded())
    {
        return std::nullopt;
    }

    return std::move(parsed.packet);
}

std::optional<bahamut::protocol::SubPacket> BuildItemPackageRequestPacket(
    std::uint32_t actorId,
    std::uint32_t packageId)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(packageId))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ItemPackageRequest),
        actorId,
        payload.Bytes());
}

bool PayloadTailIsZero(const std::vector<std::uint8_t>& payload, std::size_t start)
{
    for (std::size_t index = start; index < payload.size(); ++index)
    {
        if (payload[index] != 0)
        {
            return false;
        }
    }

    return true;
}

bahamut::protocol::map::InventoryItemPacketData MakeItem()
{
    bahamut::protocol::map::InventoryItemPacketData item;
    item.serverItemId     = 0x0102030405060708ULL;
    item.quantity         = 99;
    item.itemId           = 0x11223344;
    item.slot             = 7;
    item.dealingValue     = 0xAA;
    item.dealingMode      = 2;
    item.dealingAttached1 = 0x01020304;
    item.dealingAttached2 = 0x05060708;
    item.dealingAttached3 = 0x090A0B0C;
    item.tags             = {
        bahamut::protocol::map::kInventoryItemTagDealing,
        bahamut::protocol::map::kInventoryItemTagExclusive,
        bahamut::protocol::map::kInventoryItemTagNone,
        bahamut::protocol::map::kInventoryItemTagNone
    };
    item.tagValues = { 11, 0, 0, 0 };
    item.quality   = 5;
    return item;
}

std::vector<bahamut::protocol::map::InventoryItemPacketData> MakeItems(std::size_t count)
{
    std::vector<bahamut::protocol::map::InventoryItemPacketData> items;
    items.reserve(count);

    for (std::size_t index = 0; index < count; ++index)
    {
        bahamut::protocol::map::InventoryItemPacketData item = MakeItem();
        item.serverItemId += index;
        item.itemId += static_cast<std::uint32_t>(index);
        item.slot = static_cast<std::uint16_t>(index);
        items.push_back(item);
    }

    return items;
}

bahamut::protocol::game::support::InventoryItemModifierPacketData MakeModifiers()
{
    bahamut::protocol::game::support::InventoryItemModifierPacketData modifiers;
    modifiers.durability   = 100;
    modifiers.use          = 2;
    modifiers.materiaId    = 3;
    modifiers.materiaLife  = 4;
    modifiers.mainQuality  = 5;
    modifiers.subQuality   = { 6, 7, 8 };
    modifiers.polish       = 9;
    modifiers.param1       = 10;
    modifiers.param2       = 11;
    modifiers.param3       = 12;
    modifiers.spiritbind   = 13;
    modifiers.materiaType  = { 1, 2, 3, 4, 5 };
    modifiers.materiaGrade = { 6, 7, 8, 9, 10 };
    return modifiers;
}

bahamut::protocol::map::LinkedItemPacketData MakeLinkedItem(std::uint16_t linkedSlot = 9)
{
    return {
        linkedSlot,
        static_cast<std::uint16_t>(linkedSlot + 20),
        0
    };
}

std::vector<bahamut::protocol::map::LinkedItemPacketData> MakeLinkedItems(std::size_t count)
{
    std::vector<bahamut::protocol::map::LinkedItemPacketData> items;
    items.reserve(count);

    for (std::size_t index = 0; index < count; ++index)
    {
        items.push_back(MakeLinkedItem(static_cast<std::uint16_t>(index)));
    }

    return items;
}

std::vector<std::uint16_t> MakeSlots(std::size_t count)
{
    std::vector<std::uint16_t> slots;
    slots.reserve(count);

    for (std::size_t index = 0; index < count; ++index)
    {
        slots.push_back(static_cast<std::uint16_t>(100 + index));
    }

    return slots;
}

std::optional<std::uint16_t> ReadUInt16At(
    const std::vector<std::uint8_t>& payload,
    std::size_t                      offset)
{
    if (offset + sizeof(std::uint16_t) > payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(payload).subspan(offset));
    return reader.ReadUInt16();
}

std::optional<std::uint32_t> ReadUInt32At(
    const std::vector<std::uint8_t>& payload,
    std::size_t                      offset)
{
    if (offset + sizeof(std::uint32_t) > payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(payload).subspan(offset));
    return reader.ReadUInt32();
}

std::optional<std::uint64_t> ReadUInt64At(
    const std::vector<std::uint8_t>& payload,
    std::size_t                      offset)
{
    if (offset + sizeof(std::uint64_t) > payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(payload).subspan(offset));
    return reader.ReadUInt64();
}

void ExpectInventoryListPacket(
    const bahamut::protocol::SubPacket& packet,
    bahamut::protocol::MapServerOpcode  opcode,
    std::size_t                         subpacketSize,
    std::size_t                         payloadSize,
    std::size_t                         lastRecordOffset,
    std::uint64_t                       lastItemId)
{
    std::optional<std::uint64_t> lastRecordItemId =
        ReadUInt64At(packet.payload, lastRecordOffset);

    BAHAMUT_REQUIRE(packet.header.subpacketSize == subpacketSize, "inventory list packet should use packet size");
    BAHAMUT_REQUIRE(packet.header.sourceId == 0x100, "inventory list packet should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(packet, opcode), "inventory list packet should use opcode");
    BAHAMUT_REQUIRE(packet.payload.size() == payloadSize, "inventory list packet should use payload size");
    BAHAMUT_REQUIRE((lastRecordItemId.has_value() && *lastRecordItemId == lastItemId), "inventory list packet should write the last item record");
}

TEST_CASE("Inventory item record encodes without modifiers", "[common][inventory-packet]")
{
    bahamut::protocol::map::InventoryItemPacketData item = MakeItem();
    std::optional<std::vector<std::uint8_t>>        payload =
        bahamut::protocol::game::support::EncodeInventoryItemRecord(item);
    BAHAMUT_REQUIRE(payload.has_value(), "inventory item record should encode");

    bahamut::protocol::ByteReader            reader(*payload);
    std::optional<std::uint64_t>             serverItemId     = reader.ReadUInt64();
    std::optional<std::uint32_t>             quantity         = reader.ReadUInt32();
    std::optional<std::uint32_t>             itemId           = reader.ReadUInt32();
    std::optional<std::uint16_t>             slot             = reader.ReadUInt16();
    std::optional<std::uint8_t>              dealingValue     = reader.ReadUInt8();
    std::optional<std::uint8_t>              dealingMode      = reader.ReadUInt8();
    std::optional<std::uint32_t>             dealingAttached1 = reader.ReadUInt32();
    std::optional<std::uint32_t>             dealingAttached2 = reader.ReadUInt32();
    std::optional<std::uint32_t>             dealingAttached3 = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> tags             = reader.ReadBytes(4);
    std::optional<std::vector<std::uint8_t>> tagValues        = reader.ReadBytes(4);
    std::optional<std::uint8_t>              quality          = reader.ReadUInt8();
    std::optional<std::uint8_t>              hasModifiers     = reader.ReadUInt8();

    BAHAMUT_REQUIRE(payload->size() == bahamut::protocol::map::kInventoryItemRecordSize, "inventory item record should use size");
    BAHAMUT_REQUIRE((serverItemId.has_value() && *serverItemId == item.serverItemId), "inventory item record should write unique item id");
    BAHAMUT_REQUIRE((quantity.has_value() && *quantity == item.quantity), "inventory item record should write quantity");
    BAHAMUT_REQUIRE((itemId.has_value() && *itemId == item.itemId), "inventory item record should write item id");
    BAHAMUT_REQUIRE((slot.has_value() && *slot == item.slot), "inventory item record should write slot");
    BAHAMUT_REQUIRE((dealingValue.has_value() && *dealingValue == item.dealingValue), "inventory item record should write dealing value");
    BAHAMUT_REQUIRE((dealingMode.has_value() && *dealingMode == item.dealingMode), "inventory item record should write dealing mode");
    BAHAMUT_REQUIRE((dealingAttached1.has_value() && *dealingAttached1 == item.dealingAttached1), "inventory item record should write first dealing attachment");
    BAHAMUT_REQUIRE((dealingAttached2.has_value() && *dealingAttached2 == item.dealingAttached2), "inventory item record should write second dealing attachment");
    BAHAMUT_REQUIRE((dealingAttached3.has_value() && *dealingAttached3 == item.dealingAttached3), "inventory item record should write third dealing attachment");
    BAHAMUT_REQUIRE((tags.has_value() && (*tags)[0] == item.tags[0] && (*tags)[1] == item.tags[1]), "inventory item record should write tags");
    BAHAMUT_REQUIRE((tagValues.has_value() && (*tagValues)[0] == item.tagValues[0]), "inventory item record should write tag values");
    BAHAMUT_REQUIRE((quality.has_value() && *quality == item.quality), "inventory item record should write quality");
    BAHAMUT_REQUIRE((hasModifiers.has_value() && *hasModifiers == 0), "inventory item record should clear missing modifier flag");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*payload, 0x2A), "inventory item record should zero missing modifier payload");
}

TEST_CASE("Inventory item record encodes with modifiers", "[common][inventory-packet]")
{
    bahamut::protocol::map::InventoryItemPacketData item = MakeItem();
    item.modifiers                                       = MakeModifiers();
    std::optional<std::vector<std::uint8_t>> payload =
        bahamut::protocol::game::support::EncodeInventoryItemRecord(item);
    BAHAMUT_REQUIRE(payload.has_value(), "modified inventory item record should encode");

    bahamut::protocol::ByteReader reader(*payload);
    (void)reader.ReadBytes(0x29);
    std::optional<std::uint8_t>              hasModifiers  = reader.ReadUInt8();
    std::optional<std::uint32_t>             durability    = reader.ReadUInt32();
    std::optional<std::uint16_t>             use           = reader.ReadUInt16();
    std::optional<std::uint32_t>             materiaId     = reader.ReadUInt32();
    std::optional<std::uint32_t>             materiaLife   = reader.ReadUInt32();
    std::optional<std::uint8_t>              mainQuality   = reader.ReadUInt8();
    std::optional<std::uint8_t>              subQuality1   = reader.ReadUInt8();
    std::optional<std::uint8_t>              subQuality2   = reader.ReadUInt8();
    std::optional<std::uint8_t>              subQuality3   = reader.ReadUInt8();
    std::optional<std::uint32_t>             polish        = reader.ReadUInt32();
    std::optional<std::uint32_t>             param1        = reader.ReadUInt32();
    std::optional<std::uint32_t>             param2        = reader.ReadUInt32();
    std::optional<std::uint32_t>             param3        = reader.ReadUInt32();
    std::optional<std::uint16_t>             spiritbind    = reader.ReadUInt16();
    std::optional<std::vector<std::uint8_t>> materiaTypes  = reader.ReadBytes(5);
    std::optional<std::vector<std::uint8_t>> materiaGrades = reader.ReadBytes(5);

    BAHAMUT_REQUIRE(payload->size() == bahamut::protocol::map::kInventoryItemRecordSize, "modified inventory item record should use size");
    BAHAMUT_REQUIRE((hasModifiers.has_value() && *hasModifiers == 1), "modified inventory item record should set modifier flag");
    BAHAMUT_REQUIRE((durability.has_value() && *durability == 100), "modified inventory item record should write durability");
    BAHAMUT_REQUIRE((use.has_value() && *use == 2), "modified inventory item record should write use");
    BAHAMUT_REQUIRE((materiaId.has_value() && *materiaId == 3), "modified inventory item record should write materia id");
    BAHAMUT_REQUIRE((materiaLife.has_value() && *materiaLife == 4), "modified inventory item record should write materia life");
    BAHAMUT_REQUIRE((mainQuality.has_value() && *mainQuality == 5), "modified inventory item record should write main quality");
    BAHAMUT_REQUIRE((subQuality1.has_value() && *subQuality1 == 6), "modified inventory item record should write first sub quality");
    BAHAMUT_REQUIRE((subQuality2.has_value() && *subQuality2 == 7), "modified inventory item record should write second sub quality");
    BAHAMUT_REQUIRE((subQuality3.has_value() && *subQuality3 == 8), "modified inventory item record should write third sub quality");
    BAHAMUT_REQUIRE((polish.has_value() && *polish == 9), "modified inventory item record should write polish");
    BAHAMUT_REQUIRE((param1.has_value() && *param1 == 10), "modified inventory item record should write param1");
    BAHAMUT_REQUIRE((param2.has_value() && *param2 == 11), "modified inventory item record should write param2");
    BAHAMUT_REQUIRE((param3.has_value() && *param3 == 12), "modified inventory item record should write param3");
    BAHAMUT_REQUIRE((spiritbind.has_value() && *spiritbind == 13), "modified inventory item record should write spiritbind");
    BAHAMUT_REQUIRE((materiaTypes.has_value() && (*materiaTypes)[4] == 5), "modified inventory item record should write materia types");
    BAHAMUT_REQUIRE((materiaGrades.has_value() && (*materiaGrades)[4] == 10), "modified inventory item record should write materia grades");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*payload, 0x58), "modified inventory item record should zero modifier tail");
}

TEST_CASE("Inventory list X01 packet round-trips", "[common][inventory-packet]")
{
    bahamut::protocol::map::InventoryItemPacketData item = MakeItem();
    std::optional<bahamut::protocol::SubPacket>     packet =
        bahamut::protocol::map::BuildInventoryListX01Packet(0x100, item, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "InventoryListX01Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "InventoryListX01Packet should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint64_t>  serverItemId = reader.ReadUInt64();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x90, "InventoryListX01Packet should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "InventoryListX01Packet should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::InventoryListX01), "InventoryListX01Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "InventoryListX01Packet should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kInventoryItemRecordSize, "InventoryListX01Packet should carry one item record");
    BAHAMUT_REQUIRE((serverItemId.has_value() && *serverItemId == item.serverItemId), "InventoryListX01Packet should carry encoded item data");
}

TEST_CASE("Inventory list X08 packet round-trips with a count footer", "[common][inventory-packet]")
{
    std::vector<bahamut::protocol::map::InventoryItemPacketData> items = MakeItems(3);
    std::optional<bahamut::protocol::SubPacket>                  packet =
        bahamut::protocol::map::BuildInventoryListX08Packet(0x100, items, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "InventoryListX08Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "InventoryListX08Packet should round trip");

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(roundTrip->payload).subspan(0x380));
    std::optional<std::uint32_t> itemCount = reader.ReadUInt32();

    ExpectInventoryListPacket(*roundTrip, bahamut::protocol::MapServerOpcode::InventoryListX08, 0x3A8, 0x388, 2 * bahamut::protocol::map::kInventoryItemRecordSize, items[2].serverItemId);
    BAHAMUT_REQUIRE((itemCount.has_value() && *itemCount == 3), "InventoryListX08Packet should write count footer");
    BAHAMUT_REQUIRE(PayloadTailIsZero(roundTrip->payload, 0x384), "InventoryListX08Packet should zero payload after count footer");
}

TEST_CASE("Inventory list fixed chunk packets build", "[common][inventory-packet]")
{
    std::vector<bahamut::protocol::map::InventoryItemPacketData> x16Items = MakeItems(16);
    std::vector<bahamut::protocol::map::InventoryItemPacketData> x32Items = MakeItems(32);
    std::vector<bahamut::protocol::map::InventoryItemPacketData> x64Items = MakeItems(64);

    std::optional<bahamut::protocol::SubPacket> x16 =
        bahamut::protocol::map::BuildInventoryListX16Packet(0x100, x16Items);
    std::optional<bahamut::protocol::SubPacket> x32 =
        bahamut::protocol::map::BuildInventoryListX32Packet(0x100, x32Items);
    std::optional<bahamut::protocol::SubPacket> x64 =
        bahamut::protocol::map::BuildInventoryListX64Packet(0x100, x64Items);

    BAHAMUT_REQUIRE(x16.has_value(), "InventoryListX16Packet should build");
    BAHAMUT_REQUIRE(x32.has_value(), "InventoryListX32Packet should build");
    BAHAMUT_REQUIRE(x64.has_value(), "InventoryListX64Packet should build");

    std::optional<bahamut::protocol::SubPacket> x16RoundTrip = RoundTrip(*x16);
    std::optional<bahamut::protocol::SubPacket> x32RoundTrip = RoundTrip(*x32);
    std::optional<bahamut::protocol::SubPacket> x64RoundTrip = RoundTrip(*x64);
    BAHAMUT_REQUIRE(x16RoundTrip.has_value(), "InventoryListX16Packet should round trip");
    BAHAMUT_REQUIRE(x32RoundTrip.has_value(), "InventoryListX32Packet should round trip");
    BAHAMUT_REQUIRE(x64RoundTrip.has_value(), "InventoryListX64Packet should round trip");

    ExpectInventoryListPacket(*x16RoundTrip, bahamut::protocol::MapServerOpcode::InventoryListX16, 0x720, 0x700, 0x700 - bahamut::protocol::map::kInventoryItemRecordSize, x16Items.back().serverItemId);
    ExpectInventoryListPacket(*x32RoundTrip, bahamut::protocol::MapServerOpcode::InventoryListX32, 0xE20, 0xE00, 0xE00 - bahamut::protocol::map::kInventoryItemRecordSize, x32Items.back().serverItemId);
    ExpectInventoryListPacket(*x64RoundTrip, bahamut::protocol::MapServerOpcode::InventoryListX64, 0x1C20, 0x1C00, 0x1C00 - bahamut::protocol::map::kInventoryItemRecordSize, x64Items.back().serverItemId);
}

TEST_CASE("Inventory list chunk packets reject invalid counts", "[common][inventory-packet]")
{
    std::vector<bahamut::protocol::map::InventoryItemPacketData> emptyItems;
    std::vector<bahamut::protocol::map::InventoryItemPacketData> nineItems        = MakeItems(9);
    std::vector<bahamut::protocol::map::InventoryItemPacketData> seventeenItems   = MakeItems(17);
    std::vector<bahamut::protocol::map::InventoryItemPacketData> thirtyThreeItems = MakeItems(33);
    std::vector<bahamut::protocol::map::InventoryItemPacketData> sixtyFiveItems   = MakeItems(65);

    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildInventoryListX08Packet(0x100, emptyItems).has_value(), "InventoryListX08Packet should reject empty chunks");
    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildInventoryListX08Packet(0x100, nineItems).has_value(), "InventoryListX08Packet should reject oversized chunks");
    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildInventoryListX16Packet(0x100, seventeenItems).has_value(), "InventoryListX16Packet should reject oversized chunks");
    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildInventoryListX32Packet(0x100, thirtyThreeItems).has_value(), "InventoryListX32Packet should reject oversized chunks");
    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildInventoryListX64Packet(0x100, sixtyFiveItems).has_value(), "InventoryListX64Packet should reject oversized chunks");
}

TEST_CASE("Linked item record encodes its linked slot", "[common][inventory-packet]")
{
    bahamut::protocol::map::LinkedItemPacketData item = MakeLinkedItem();
    std::optional<std::vector<std::uint8_t>>     payload =
        bahamut::protocol::game::support::EncodeLinkedItemRecord(item);
    BAHAMUT_REQUIRE(payload.has_value(), "linked item record should encode");

    bahamut::protocol::ByteReader reader(*payload);
    std::optional<std::uint16_t>  linkedSlot      = reader.ReadUInt16();
    std::optional<std::uint16_t>  sourceSlot      = reader.ReadUInt16();
    std::optional<std::uint16_t>  sourcePackageId = reader.ReadUInt16();

    BAHAMUT_REQUIRE(payload->size() == bahamut::protocol::map::kLinkedItemRecordSize, "linked item record should use size");
    BAHAMUT_REQUIRE((linkedSlot.has_value() && *linkedSlot == item.linkedSlot), "linked item record should write linked slot");
    BAHAMUT_REQUIRE((sourceSlot.has_value() && *sourceSlot == item.sourceSlot), "linked item record should write source slot");
    BAHAMUT_REQUIRE((sourcePackageId.has_value() && *sourcePackageId == item.sourcePackageId), "linked item record should write source package id");
}

TEST_CASE("Linked item list X01 packet round-trips", "[common][inventory-packet]")
{
    bahamut::protocol::map::LinkedItemPacketData item = MakeLinkedItem();
    std::optional<bahamut::protocol::SubPacket>  packet =
        bahamut::protocol::map::BuildLinkedItemListX01Packet(0x100, item, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "LinkedItemListX01Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "LinkedItemListX01Packet should round trip");

    std::optional<std::uint16_t> linkedSlot      = ReadUInt16At(roundTrip->payload, 0);
    std::optional<std::uint16_t> sourceSlot      = ReadUInt16At(roundTrip->payload, 2);
    std::optional<std::uint16_t> sourcePackageId = ReadUInt16At(roundTrip->payload, 4);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "LinkedItemListX01Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::LinkedItemListX01), "LinkedItemListX01Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "LinkedItemListX01Packet should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "LinkedItemListX01Packet should use payload size");
    BAHAMUT_REQUIRE((linkedSlot.has_value() && *linkedSlot == item.linkedSlot), "LinkedItemListX01Packet should write linked slot");
    BAHAMUT_REQUIRE((sourceSlot.has_value() && *sourceSlot == item.sourceSlot), "LinkedItemListX01Packet should write source slot");
    BAHAMUT_REQUIRE((sourcePackageId.has_value() && *sourcePackageId == item.sourcePackageId), "LinkedItemListX01Packet should write source package");
    BAHAMUT_REQUIRE(PayloadTailIsZero(roundTrip->payload, 6), "LinkedItemListX01Packet should zero payload tail");
}

TEST_CASE("Linked item list X08 packet round-trips", "[common][inventory-packet]")
{
    std::vector<bahamut::protocol::map::LinkedItemPacketData> items = MakeLinkedItems(3);
    std::optional<bahamut::protocol::SubPacket>               packet =
        bahamut::protocol::map::BuildLinkedItemListX08Packet(0x100, items, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "LinkedItemListX08Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "LinkedItemListX08Packet should round trip");

    std::optional<std::uint16_t> lastLinkedSlot = ReadUInt16At(roundTrip->payload, 12);
    std::optional<std::uint32_t> itemCount      = ReadUInt32At(roundTrip->payload, 0x30);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x58, "LinkedItemListX08Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::LinkedItemListX08), "LinkedItemListX08Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x38, "LinkedItemListX08Packet should use payload size");
    BAHAMUT_REQUIRE((lastLinkedSlot.has_value() && *lastLinkedSlot == items[2].linkedSlot), "LinkedItemListX08Packet should write linked item records");
    BAHAMUT_REQUIRE((itemCount.has_value() && *itemCount == 3), "LinkedItemListX08Packet should write count footer");
    BAHAMUT_REQUIRE(PayloadTailIsZero(roundTrip->payload, 0x34), "LinkedItemListX08Packet should zero payload tail");
}

TEST_CASE("Linked item list fixed chunk packets build", "[common][inventory-packet]")
{
    std::vector<bahamut::protocol::map::LinkedItemPacketData> x16Items = MakeLinkedItems(16);
    std::vector<bahamut::protocol::map::LinkedItemPacketData> x32Items = MakeLinkedItems(32);
    std::vector<bahamut::protocol::map::LinkedItemPacketData> x64Items = MakeLinkedItems(64);

    std::optional<bahamut::protocol::SubPacket> x16 =
        bahamut::protocol::map::BuildLinkedItemListX16Packet(0x100, x16Items);
    std::optional<bahamut::protocol::SubPacket> x32 =
        bahamut::protocol::map::BuildLinkedItemListX32Packet(0x100, x32Items);
    std::optional<bahamut::protocol::SubPacket> x64 =
        bahamut::protocol::map::BuildLinkedItemListX64Packet(0x100, x64Items);

    BAHAMUT_REQUIRE(x16.has_value(), "LinkedItemListX16Packet should build");
    BAHAMUT_REQUIRE(x32.has_value(), "LinkedItemListX32Packet should build");
    BAHAMUT_REQUIRE(x64.has_value(), "LinkedItemListX64Packet should build");

    std::optional<bahamut::protocol::SubPacket> x16RoundTrip = RoundTrip(*x16);
    std::optional<bahamut::protocol::SubPacket> x32RoundTrip = RoundTrip(*x32);
    std::optional<bahamut::protocol::SubPacket> x64RoundTrip = RoundTrip(*x64);
    BAHAMUT_REQUIRE(x16RoundTrip.has_value(), "LinkedItemListX16Packet should round trip");
    BAHAMUT_REQUIRE(x32RoundTrip.has_value(), "LinkedItemListX32Packet should round trip");
    BAHAMUT_REQUIRE(x64RoundTrip.has_value(), "LinkedItemListX64Packet should round trip");

    std::optional<std::uint16_t> x16LastSlot =
        ReadUInt16At(x16RoundTrip->payload, 15 * bahamut::protocol::map::kLinkedItemRecordSize);
    std::optional<std::uint16_t> x32LastSlot =
        ReadUInt16At(x32RoundTrip->payload, 31 * bahamut::protocol::map::kLinkedItemRecordSize);
    std::optional<std::uint16_t> x64LastSlot =
        ReadUInt16At(x64RoundTrip->payload, 63 * bahamut::protocol::map::kLinkedItemRecordSize);

    BAHAMUT_REQUIRE(x16RoundTrip->header.subpacketSize == 0x80, "LinkedItemListX16Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*x16RoundTrip, bahamut::protocol::MapServerOpcode::LinkedItemListX16), "LinkedItemListX16Packet should use opcode");
    BAHAMUT_REQUIRE((x16LastSlot.has_value() && *x16LastSlot == x16Items.back().linkedSlot), "LinkedItemListX16Packet should write final linked record");
    BAHAMUT_REQUIRE(x32RoundTrip->header.subpacketSize == 0xE0, "LinkedItemListX32Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*x32RoundTrip, bahamut::protocol::MapServerOpcode::LinkedItemListX32), "LinkedItemListX32Packet should use opcode");
    BAHAMUT_REQUIRE((x32LastSlot.has_value() && *x32LastSlot == x32Items.back().linkedSlot), "LinkedItemListX32Packet should write final linked record");
    BAHAMUT_REQUIRE(x64RoundTrip->header.subpacketSize == 0x1A0, "LinkedItemListX64Packet should use body-fitting packet size");
    BAHAMUT_REQUIRE(HasOpcode(*x64RoundTrip, bahamut::protocol::MapServerOpcode::LinkedItemListX64), "LinkedItemListX64Packet should use opcode");
    BAHAMUT_REQUIRE((x64LastSlot.has_value() && *x64LastSlot == x64Items.back().linkedSlot), "LinkedItemListX64Packet should write final linked record");
}

TEST_CASE("Linked item list chunk packets reject invalid counts", "[common][inventory-packet]")
{
    std::vector<bahamut::protocol::map::LinkedItemPacketData> emptyItems;
    std::vector<bahamut::protocol::map::LinkedItemPacketData> nineItems        = MakeLinkedItems(9);
    std::vector<bahamut::protocol::map::LinkedItemPacketData> seventeenItems   = MakeLinkedItems(17);
    std::vector<bahamut::protocol::map::LinkedItemPacketData> thirtyThreeItems = MakeLinkedItems(33);
    std::vector<bahamut::protocol::map::LinkedItemPacketData> sixtyFiveItems   = MakeLinkedItems(65);

    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildLinkedItemListX08Packet(0x100, emptyItems).has_value(), "LinkedItemListX08Packet should reject empty chunks");
    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildLinkedItemListX08Packet(0x100, nineItems).has_value(), "LinkedItemListX08Packet should reject oversized chunks");
    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildLinkedItemListX16Packet(0x100, seventeenItems).has_value(), "LinkedItemListX16Packet should reject oversized chunks");
    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildLinkedItemListX32Packet(0x100, thirtyThreeItems).has_value(), "LinkedItemListX32Packet should reject oversized chunks");
    BAHAMUT_REQUIRE(!bahamut::protocol::map::BuildLinkedItemListX64Packet(0x100, sixtyFiveItems).has_value(), "LinkedItemListX64Packet should reject oversized chunks");
}

TEST_CASE("Inventory remove X01 packet round-trips", "[common][inventory-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildInventoryRemoveX01Packet(0x100, 7, 0x11223344);
    BAHAMUT_REQUIRE(packet.has_value(), "InventoryRemoveX01Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "InventoryRemoveX01Packet should round trip");

    std::optional<std::uint16_t> slot = ReadUInt16At(roundTrip->payload, 0);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "InventoryRemoveX01Packet should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "InventoryRemoveX01Packet should preserve source actor");
    BAHAMUT_REQUIRE((roundTrip->gameMessage.has_value() && roundTrip->gameMessage->timestamp == 0x11223344), "InventoryRemoveX01Packet should preserve timestamp");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::InventoryRemoveX01), "InventoryRemoveX01Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kInventoryRemoveX01PayloadSize, "InventoryRemoveX01Packet should use payload size");
    BAHAMUT_REQUIRE((slot.has_value() && *slot == 7), "InventoryRemoveX01Packet should write removed slot");
    BAHAMUT_REQUIRE(PayloadTailIsZero(roundTrip->payload, bahamut::protocol::map::kInventoryRemoveSlotRecordSize), "InventoryRemoveX01Packet should zero payload tail");
}

TEST_CASE("Inventory remove X08 packet round-trips", "[common][inventory-packet]")
{
    std::vector<std::uint16_t>                  slots = MakeSlots(5);
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildInventoryRemoveX08Packet(0x100, slots, 2, 0x11223344);
    BAHAMUT_REQUIRE(packet.has_value(), "InventoryRemoveX08Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "InventoryRemoveX08Packet should round trip");

    std::optional<std::uint16_t> firstSlot = ReadUInt16At(roundTrip->payload, 0);
    std::optional<std::uint16_t> lastSlot  = ReadUInt16At(
        roundTrip->payload,
        2 * bahamut::protocol::map::kInventoryRemoveSlotRecordSize);

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x38, "InventoryRemoveX08Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::InventoryRemoveX08), "InventoryRemoveX08Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kInventoryRemoveX08PayloadSize, "InventoryRemoveX08Packet should use payload size");
    BAHAMUT_REQUIRE((firstSlot.has_value() && *firstSlot == slots[2]), "InventoryRemoveX08Packet should write first slot from offset");
    BAHAMUT_REQUIRE((lastSlot.has_value() && *lastSlot == slots[4]), "InventoryRemoveX08Packet should write last slot from offset");
    BAHAMUT_REQUIRE(roundTrip->payload[bahamut::protocol::map::kInventoryRemoveX08CountOffset] == 3, "InventoryRemoveX08Packet should write count footer");
    BAHAMUT_REQUIRE(roundTrip->payload[bahamut::protocol::map::kInventoryRemoveX08CountOffset + 1] == 0, "InventoryRemoveX08Packet should zero tail after count");
}

TEST_CASE("Inventory remove fixed chunk packets build", "[common][inventory-packet]")
{
    std::vector<std::uint16_t> x16Slots = MakeSlots(20);
    std::vector<std::uint16_t> x32Slots = MakeSlots(35);
    std::vector<std::uint16_t> x64Slots = MakeSlots(70);

    std::optional<bahamut::protocol::SubPacket> x16 =
        bahamut::protocol::map::BuildInventoryRemoveX16Packet(0x100, x16Slots, 4);
    std::optional<bahamut::protocol::SubPacket> x32 =
        bahamut::protocol::map::BuildInventoryRemoveX32Packet(0x100, x32Slots, 3);
    std::optional<bahamut::protocol::SubPacket> x64 =
        bahamut::protocol::map::BuildInventoryRemoveX64Packet(0x100, x64Slots, 6);

    BAHAMUT_REQUIRE(x16.has_value(), "InventoryRemoveX16Packet should build");
    BAHAMUT_REQUIRE(x32.has_value(), "InventoryRemoveX32Packet should build");
    BAHAMUT_REQUIRE(x64.has_value(), "InventoryRemoveX64Packet should build");

    std::optional<bahamut::protocol::SubPacket> x16RoundTrip = RoundTrip(*x16);
    std::optional<bahamut::protocol::SubPacket> x32RoundTrip = RoundTrip(*x32);
    std::optional<bahamut::protocol::SubPacket> x64RoundTrip = RoundTrip(*x64);
    BAHAMUT_REQUIRE(x16RoundTrip.has_value(), "InventoryRemoveX16Packet should round trip");
    BAHAMUT_REQUIRE(x32RoundTrip.has_value(), "InventoryRemoveX32Packet should round trip");
    BAHAMUT_REQUIRE(x64RoundTrip.has_value(), "InventoryRemoveX64Packet should round trip");

    std::optional<std::uint16_t> x16FirstSlot = ReadUInt16At(x16RoundTrip->payload, 0);
    std::optional<std::uint16_t> x16LastSlot =
        ReadUInt16At(x16RoundTrip->payload, 15 * bahamut::protocol::map::kInventoryRemoveSlotRecordSize);
    std::optional<std::uint16_t> x32FirstSlot = ReadUInt16At(x32RoundTrip->payload, 0);
    std::optional<std::uint16_t> x32LastSlot =
        ReadUInt16At(x32RoundTrip->payload, 31 * bahamut::protocol::map::kInventoryRemoveSlotRecordSize);
    std::optional<std::uint16_t> x64FirstSlot = ReadUInt16At(x64RoundTrip->payload, 0);
    std::optional<std::uint16_t> x64LastSlot =
        ReadUInt16At(x64RoundTrip->payload, 63 * bahamut::protocol::map::kInventoryRemoveSlotRecordSize);

    BAHAMUT_REQUIRE(x16RoundTrip->header.subpacketSize == 0x40, "InventoryRemoveX16Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*x16RoundTrip, bahamut::protocol::MapServerOpcode::InventoryRemoveX16), "InventoryRemoveX16Packet should use opcode");
    BAHAMUT_REQUIRE((x16FirstSlot.has_value() && *x16FirstSlot == x16Slots[4]), "InventoryRemoveX16Packet should write first slot from offset");
    BAHAMUT_REQUIRE((x16LastSlot.has_value() && *x16LastSlot == x16Slots[19]), "InventoryRemoveX16Packet should clamp at 16 slots");
    BAHAMUT_REQUIRE(x32RoundTrip->header.subpacketSize == 0x60, "InventoryRemoveX32Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*x32RoundTrip, bahamut::protocol::MapServerOpcode::InventoryRemoveX32), "InventoryRemoveX32Packet should use opcode");
    BAHAMUT_REQUIRE((x32FirstSlot.has_value() && *x32FirstSlot == x32Slots[3]), "InventoryRemoveX32Packet should write first slot from offset");
    BAHAMUT_REQUIRE((x32LastSlot.has_value() && *x32LastSlot == x32Slots[34]), "InventoryRemoveX32Packet should clamp at 32 slots");
    BAHAMUT_REQUIRE(x64RoundTrip->header.subpacketSize == 0xA0, "InventoryRemoveX64Packet should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*x64RoundTrip, bahamut::protocol::MapServerOpcode::InventoryRemoveX64), "InventoryRemoveX64Packet should use opcode");
    BAHAMUT_REQUIRE((x64FirstSlot.has_value() && *x64FirstSlot == x64Slots[6]), "InventoryRemoveX64Packet should write first slot from offset");
    BAHAMUT_REQUIRE((x64LastSlot.has_value() && *x64LastSlot == x64Slots[69]), "InventoryRemoveX64Packet should clamp at 64 slots");
}

TEST_CASE("Item package request packet parses its fields", "[common][inventory-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildItemPackageRequestPacket(0x100, 99);
    BAHAMUT_REQUIRE(packet.has_value(), "ItemPackageRequestPacket should build");

    bahamut::protocol::map::ItemPackageRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseItemPackageRequestPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "ItemPackageRequestPacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->actorId == 0x100, "ItemPackageRequestPacket should preserve actor id");
    BAHAMUT_REQUIRE(parsed.packet->packageId == 99, "ItemPackageRequestPacket should preserve package id");
}

TEST_CASE("Item package request packet rejects an invalid shape", "[common][inventory-packet]")
{
    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
            0x100,
            {});
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ItemPackageRequest),
            0x100,
            {});

    BAHAMUT_REQUIRE((wrongOpcode.has_value() && shortPayload.has_value()), "invalid ItemPackageRequestPacket fixtures should build");

    bahamut::protocol::map::ItemPackageRequestPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseItemPackageRequestPacket(*wrongOpcode);
    bahamut::protocol::map::ItemPackageRequestPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseItemPackageRequestPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "ItemPackageRequestPacket should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "ItemPackageRequestPacket should preserve wrong opcode error");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "ItemPackageRequestPacket should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "ItemPackageRequestPacket should preserve short payload error");
}

// The package is a u8 at +0x04; +0x05..+0x07 are never written by the client.
// xivl-decomp:docs/net/retainer-item-storage.md, "Package request".
TEST_CASE("Item package request packet ignores bytes after the package", "[common][inventory-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildItemPackageRequestPacket(0x100, 0xFFEEDD63U);
    BAHAMUT_REQUIRE(packet.has_value(), "junk-tail ItemPackageRequestPacket should build");

    bahamut::protocol::map::ItemPackageRequestPacketParseResult parsed =
        bahamut::protocol::map::ParseItemPackageRequestPacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "junk-tail ItemPackageRequestPacket should parse");
    BAHAMUT_REQUIRE(parsed.packet->actorId == 0x100, "junk-tail ItemPackageRequestPacket should keep the actor id");
    BAHAMUT_REQUIRE(parsed.packet->packageId == 99, "junk-tail ItemPackageRequestPacket should read only the package byte");
}

} // namespace
