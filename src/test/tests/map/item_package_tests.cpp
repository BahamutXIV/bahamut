#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "data/enums/job_stone.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "inventory/item_package.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace
{

std::optional<std::uint64_t> ReadUInt64At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset + sizeof(std::uint64_t) > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt64();
}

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

bahamut::map::CharacterInventoryItem MakeItem(std::uint64_t serverItemId = 5001)
{
    bahamut::map::CharacterInventoryItem item;
    item.serverItemId = serverItemId;
    item.itemId       = 6001 + static_cast<std::uint32_t>(serverItemId - 5001);
    item.quantity     = 3;
    item.quality      = 4;
    return item;
}

bahamut::map::CharacterItemPackage MakePackage(
    std::uint16_t packageId,
    std::size_t   itemCount)
{
    bahamut::map::CharacterItemPackage itemPackage;
    itemPackage.packageId = packageId;
    itemPackage.items.reserve(itemCount);

    for (std::size_t index = 0; index < itemCount; ++index)
    {
        itemPackage.items.push_back(MakeItem(5001 + index));
    }

    return itemPackage;
}

TEST_CASE("Item package capacities match the known packages and unknown ones do not resolve", "[map][item-package]")
{
    std::optional<std::uint16_t> normal =
        bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageNormal);
    std::optional<std::uint16_t> currency =
        bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageCurrencyCrystals);
    std::optional<std::uint16_t> keyItems =
        bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageKeyItems);
    std::optional<std::uint16_t> loot =
        bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageLoot);
    std::optional<std::uint16_t> meld =
        bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageMeldRequest);
    std::optional<std::uint16_t> bazaar =
        bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageBazaar);

    BAHAMUT_REQUIRE((normal.has_value() && *normal == 200), "normal package capacity should match");
    BAHAMUT_REQUIRE((currency.has_value() && *currency == 320), "currency package capacity should match");
    BAHAMUT_REQUIRE((keyItems.has_value() && *keyItems == 500), "key item package capacity should match");
    BAHAMUT_REQUIRE((loot.has_value() && *loot == 10), "loot package capacity should match");
    BAHAMUT_REQUIRE((meld.has_value() && *meld == 4), "meld-request package capacity should match");
    BAHAMUT_REQUIRE((bazaar.has_value() && *bazaar == 10), "bazaar package capacity should match");
    BAHAMUT_REQUIRE(!bahamut::map::GetCharacterItemPackageCapacity(0x1234).has_value(), "unknown package capacity should not resolve");
}

TEST_CASE("Job stone possession requires a positive stack in the key item package", "[map][item-package]")
{
    struct StoneCase
    {
        bahamut::JobStone stone;
        std::uint32_t     itemId;
        std::uint32_t     otherItemId;
    };

    constexpr std::array<StoneCase, 7> kCases = { {
        { bahamut::JobStone::Paladin, 2000201, 2000202 },
        { bahamut::JobStone::Monk, 2000202, 2000201 },
        { bahamut::JobStone::Warrior, 2000203, 2000204 },
        { bahamut::JobStone::Dragoon, 2000204, 2000203 },
        { bahamut::JobStone::Bard, 2000205, 2000206 },
        { bahamut::JobStone::WhiteMage, 2000206, 2000207 },
        { bahamut::JobStone::BlackMage, 2000207, 2000205 },
    } };

    for (const StoneCase& test : kCases)
    {
        INFO("requested stone item " << test.itemId);
        bahamut::map::CharacterItemPackage keyItems =
            MakePackage(bahamut::map::kCharacterItemPackageKeyItems, 0);

        INFO("An absent item cannot satisfy possession");
        REQUIRE(!bahamut::map::HasJobStone(keyItems, test.stone));

        // Catalog identity, not instance identity, determines the matching stone.
        keyItems.items.push_back({ test.itemId, test.otherItemId, 1, 1 });
        INFO("a different stone with a positive quantity, item " << test.otherItemId);
        REQUIRE(!bahamut::map::HasJobStone(keyItems, test.stone));

        keyItems.items.push_back({ 5002, test.itemId, 0, 1 });
        INFO("The matching catalog has zero quantity beside a positive foreign stack");
        REQUIRE(!bahamut::map::HasJobStone(keyItems, test.stone));

        keyItems.items[1].quantity = 1;
        INFO("One matching key item satisfies possession after an unrelated item");
        REQUIRE(bahamut::map::HasJobStone(keyItems, test.stone));

        keyItems.items[1].quantity = 2;
        INFO("Possession accepts any positive quantity rather than only one");
        REQUIRE(bahamut::map::HasJobStone(keyItems, test.stone));

        for (const std::uint16_t packageId :
             std::array<std::uint16_t, 3>{ 0, 99, 101 })
        {
            INFO("Matching positive stack in non-key server package " << packageId);
            bahamut::map::CharacterItemPackage wrongPackage = keyItems;
            wrongPackage.packageId                          = packageId;
            REQUIRE(!bahamut::map::HasJobStone(wrongPackage, test.stone));
        }

        keyItems.items[1].quantity = 0;
        keyItems.items.push_back({ 5003, test.itemId, 1, 1 });
        INFO("An earlier empty matching stack does not hide a later positive stack");
        REQUIRE(bahamut::map::HasJobStone(keyItems, test.stone));
    }
}

TEST_CASE("Inventory item packet data maps the loaded item fields", "[map][item-package]")
{
    bahamut::map::CharacterInventoryItem item = MakeItem();
    bahamut::map::CharacterItemDealing   dealing;
    dealing.dealingValue     = 10;
    dealing.dealingMode      = 2;
    dealing.dealingAttached1 = 101;
    dealing.dealingAttached2 = 102;
    dealing.dealingAttached3 = 103;
    dealing.dealingTag       = bahamut::protocol::map::kInventoryItemTagDealing;
    dealing.bazaarMode       = 11;
    item.dealing             = dealing;

    bahamut::map::CharacterItemModifiers modifiers;
    modifiers.durability  = 1000;
    modifiers.mainQuality = 7;
    modifiers.subQuality  = { 1, 2, 3 };
    modifiers.param1      = 501;
    modifiers.param2      = 502;
    modifiers.param3      = 503;
    modifiers.spiritbind  = 55;
    modifiers.materia     = { 0x0102, 0x0304, 0x0506, 0x0708, 0x090A };
    item.modifiers        = modifiers;

    bahamut::protocol::map::InventoryItemPacketData packetData =
        bahamut::map::BuildInventoryItemPacketData(item, 9);

    BAHAMUT_REQUIRE(packetData.serverItemId == item.serverItemId, "packet item should preserve server item id");
    BAHAMUT_REQUIRE(packetData.quantity == item.quantity, "packet item should preserve quantity");
    BAHAMUT_REQUIRE(packetData.itemId == item.itemId, "packet item should preserve item id");
    BAHAMUT_REQUIRE(packetData.slot == 9, "packet item should use planner slot");
    BAHAMUT_REQUIRE(packetData.dealingValue == dealing.dealingValue, "packet item should preserve dealing value");
    BAHAMUT_REQUIRE(packetData.dealingMode == dealing.dealingMode, "packet item should preserve dealing mode");
    BAHAMUT_REQUIRE(packetData.tags[0] == dealing.dealingTag, "packet item should preserve dealing tag");
    BAHAMUT_REQUIRE(packetData.tagValues[0] == dealing.bazaarMode, "packet item should preserve bazaar mode");
    BAHAMUT_REQUIRE(packetData.modifiers.has_value(), "packet item should keep modifiers");
    BAHAMUT_REQUIRE(packetData.modifiers->durability == modifiers.durability, "packet item should preserve durability");
    BAHAMUT_REQUIRE(packetData.modifiers->materiaType[0] == 0x02, "packet item should unpack materia type");
    BAHAMUT_REQUIRE(packetData.modifiers->materiaGrade[0] == 0x01, "packet item should unpack materia grade");
}

TEST_CASE("An item without saved modifiers sends its quality in the modifier block", "[map][item-package]")
{
    bahamut::map::CharacterInventoryItem item = MakeItem();
    item.itemId                               = 3010003;
    item.quality                              = 2;

    const std::optional<std::vector<std::uint8_t>> record =
        bahamut::protocol::game::support::EncodeInventoryItemRecord(
            bahamut::map::BuildInventoryItemPacketData(item, 0));
    REQUIRE(record.has_value());

    std::vector<std::uint8_t> expected(bahamut::protocol::map::kInventoryItemRecordSize - 0x28, 0);
    expected[0] = 2; // record quality
    expected[1] = 1; // block present
    for (std::size_t offset = 14; offset < 18; ++offset)
    {
        expected[2 + offset] = 2; // main and sub quality
    }
    CHECK(std::vector<std::uint8_t>(record->begin() + 0x28, record->end()) == expected);
}

TEST_CASE("The modifier block is sent from catalog id 3000000 up", "[map][item-package]")
{
    bahamut::map::CharacterInventoryItem item = MakeItem();
    item.quality                              = 1;

    item.itemId = 2999999;
    CHECK(!bahamut::map::BuildInventoryItemPacketData(item, 0).modifiers.has_value());

    item.itemId      = 3000000;
    const auto block = bahamut::map::BuildInventoryItemPacketData(item, 0).modifiers;
    REQUIRE(block.has_value());
    CHECK(block->mainQuality == 1);
    CHECK(block->subQuality == std::array<std::uint8_t, 3>{ 1, 1, 1 });
}

TEST_CASE("Saved modifiers send the record quality as their quality bytes", "[map][item-package]")
{
    bahamut::map::CharacterInventoryItem item = MakeItem();
    item.itemId                               = 8010115;
    item.quality                              = 2;
    bahamut::map::CharacterItemModifiers modifiers;
    modifiers.durability = 7000;
    modifiers.spiritbind = 55;
    item.modifiers       = modifiers;

    const auto block = bahamut::map::BuildInventoryItemPacketData(item, 0).modifiers;
    REQUIRE(block.has_value());
    CHECK(block->durability == 7000);
    CHECK(block->spiritbind == 55);
    CHECK(block->mainQuality == 2);
    CHECK(block->subQuality == std::array<std::uint8_t, 3>{ 2, 2, 2 });
}

TEST_CASE("Inventory item packet data tags exclusive items without disturbing the dealing tag", "[map][item-package]")
{
    bahamut::map::CharacterInventoryItem item = MakeItem();
    bahamut::map::CharacterItemDealing   dealing;
    dealing.dealingTag = bahamut::protocol::map::kInventoryItemTagDealing;
    dealing.bazaarMode = 11;
    item.dealing       = dealing;

    const auto plain = bahamut::map::BuildInventoryItemPacketData(item, 9);
    BAHAMUT_REQUIRE(plain.tags[1] == bahamut::protocol::map::kInventoryItemTagNone, "a nonexclusive item should leave the exclusive tag clear");

    item.exclusive       = true;
    const auto exclusive = bahamut::map::BuildInventoryItemPacketData(item, 9);
    BAHAMUT_REQUIRE(exclusive.tags[1] == bahamut::protocol::map::kInventoryItemTagExclusive, "an exclusive item should carry tag 3 in the second tag byte");
    BAHAMUT_REQUIRE((exclusive.tags[0] == dealing.dealingTag && exclusive.tagValues[0] == dealing.bazaarMode), "the exclusive tag should not disturb the dealing tag");

    item.dealing.reset();
    const auto bare = bahamut::map::BuildInventoryItemPacketData(item, 9);
    BAHAMUT_REQUIRE((bare.tags[0] == bahamut::protocol::map::kInventoryItemTagNone && bare.tags[1] == bahamut::protocol::map::kInventoryItemTagExclusive), "an exclusive item without a dealing row should still carry tag 3");
}

TEST_CASE("Empty item package builds the inventory set envelope", "[map][item-package]")
{
    bahamut::map::CharacterItemPackage itemPackage =
        MakePackage(bahamut::map::kCharacterItemPackageNormal, 0);
    bahamut::map::ItemPackagePlan plan =
        bahamut::map::BuildFullItemPackagePlan(0x100, itemPackage);
    BAHAMUT_REQUIRE(plan.Succeeded(), "empty item package plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 2, "empty item package plan should only emit set envelope");

    const bahamut::protocol::SubPacket& begin        = *plan.entries[0].packet;
    const bahamut::protocol::SubPacket& end          = *plan.entries[1].packet;
    std::optional<std::uint32_t>        payloadActor = ReadUInt32At(begin, 0);
    std::optional<std::uint16_t>        capacity     = ReadUInt16At(begin, 4);
    std::optional<std::uint16_t>        packageId    = ReadUInt16At(begin, 6);

    BAHAMUT_REQUIRE(plan.entries[0].kind == bahamut::map::ItemPackageEntryKind::InventorySetBeginPacket, "empty item package should begin with set-begin");
    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::ItemPackageEntryKind::InventorySetEndPacket, "empty item package should end with set-end");
    BAHAMUT_REQUIRE(HasOpcode(begin, bahamut::protocol::MapServerOpcode::InventorySetBegin), "empty item package should build InventorySetBegin");
    BAHAMUT_REQUIRE(HasOpcode(end, bahamut::protocol::MapServerOpcode::InventorySetEnd), "empty item package should build InventorySetEnd");
    BAHAMUT_REQUIRE((payloadActor.has_value() && *payloadActor == 0x100), "empty item package set-begin should write actor");
    BAHAMUT_REQUIRE((capacity.has_value() && *capacity == 200), "empty item package set-begin should write package capacity");
    BAHAMUT_REQUIRE((packageId.has_value() && *packageId == bahamut::map::kCharacterItemPackageNormal), "empty item package set-begin should write package id");
}

TEST_CASE("A single item package builds one inventory list packet", "[map][item-package]")
{
    bahamut::map::CharacterItemPackage itemPackage =
        MakePackage(bahamut::map::kCharacterItemPackageNormal, 1);
    bahamut::map::ItemPackagePlan plan =
        bahamut::map::BuildFullItemPackagePlan(0x100, itemPackage);
    BAHAMUT_REQUIRE(plan.Succeeded(), "single item package plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 3, "single item package plan should emit begin, item, and end");

    const bahamut::map::ItemPackageEntry& listEntry    = plan.entries[1];
    const bahamut::protocol::SubPacket&   listPacket   = *listEntry.packet;
    std::optional<std::uint64_t>          serverItemId = ReadUInt64At(listPacket, 0);
    std::optional<std::uint16_t>          slot         = ReadUInt16At(listPacket, 16);

    BAHAMUT_REQUIRE(listEntry.kind == bahamut::map::ItemPackageEntryKind::InventoryListPacket, "single item package should include a list packet");
    BAHAMUT_REQUIRE(listEntry.firstSlot == 0, "single item package list packet should start at slot zero");
    BAHAMUT_REQUIRE(listEntry.itemCount == 1, "single item package list packet should contain one item");
    BAHAMUT_REQUIRE(HasOpcode(listPacket, bahamut::protocol::MapServerOpcode::InventoryListX01), "single item package should use InventoryListX01");
    BAHAMUT_REQUIRE((serverItemId.has_value() && *serverItemId == itemPackage.items[0].serverItemId), "single item package should write item id");
    BAHAMUT_REQUIRE((slot.has_value() && *slot == 0), "single item package should assign slot by package order");
}

TEST_CASE("A large item package sends X32 then X08 then X01 list chunks", "[map][item-package]")
{
    bahamut::map::CharacterItemPackage itemPackage =
        MakePackage(bahamut::map::kCharacterItemPackageNormal, 73);
    bahamut::map::ItemPackagePlan plan =
        bahamut::map::BuildFullItemPackagePlan(0x100, itemPackage);
    BAHAMUT_REQUIRE(plan.Succeeded(), "large item package plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 6, "large item package plan should emit four list chunks plus envelope");

    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[1].packet, bahamut::protocol::MapServerOpcode::InventoryListX32), "large item package should start with X32 chunk");
    BAHAMUT_REQUIRE((plan.entries[1].firstSlot == 0 && plan.entries[1].itemCount == 32), "first X32 chunk should cover first 32 slots");
    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[2].packet, bahamut::protocol::MapServerOpcode::InventoryListX32), "large item package should repeat the X32 chunk");
    BAHAMUT_REQUIRE((plan.entries[2].firstSlot == 32 && plan.entries[2].itemCount == 32), "second X32 chunk should cover next 32 slots");
    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[3].packet, bahamut::protocol::MapServerOpcode::InventoryListX08), "large item package should continue with X08 chunk");
    BAHAMUT_REQUIRE((plan.entries[3].firstSlot == 64 && plan.entries[3].itemCount == 8), "large item package X08 chunk should cover next eight slots");
    BAHAMUT_REQUIRE(HasOpcode(*plan.entries[4].packet, bahamut::protocol::MapServerOpcode::InventoryListX01), "large item package should finish list data with X01 chunk");
    BAHAMUT_REQUIRE((plan.entries[4].firstSlot == 72 && plan.entries[4].itemCount == 1), "large item package X01 chunk should cover final slot");
}

TEST_CASE("Full package chunks fit the client assembly buffer", "[map][item-package]")
{
    const std::size_t                  count = GENERATE(std::size_t{ 64 }, std::size_t{ 150 }, std::size_t{ 200 });
    bahamut::map::CharacterItemPackage itemPackage =
        MakePackage(bahamut::map::kCharacterItemPackageNormal, count);
    bahamut::map::ItemPackagePlan plan =
        bahamut::map::BuildFullItemPackagePlan(0x100, itemPackage);
    BAHAMUT_REQUIRE(plan.Succeeded(), "full item package plan should succeed");
    CAPTURE(count);
    // The tail takes one X16 block, then X08 blocks.
    const std::size_t tail = count % 32;
    CHECK(plan.entries.size() == 2 + count / 32 + tail / 16 + (tail % 16 + 7) / 8);
    for (const auto& entry : plan.entries)
    {
        CHECK_FALSE(HasOpcode(*entry.packet, bahamut::protocol::MapServerOpcode::InventoryListX64));
        // The world adds a 0x10 container header around each subpacket.
        CHECK(entry.packet->header.subpacketSize + 0x10 <= 0x1000);
    }
}

TEST_CASE("Item package keeps modifiers in the inventory rows", "[map][item-package]")
{
    bahamut::map::CharacterItemPackage itemPackage =
        MakePackage(bahamut::map::kCharacterItemPackageNormal, 3);
    bahamut::map::CharacterItemModifiers modifiers;
    modifiers.durability           = 0x1234;
    modifiers.mainQuality          = 0x10;
    modifiers.spiritbind           = 0x4242;
    itemPackage.items[1].modifiers = modifiers;

    bahamut::map::ItemPackagePlan plan =
        bahamut::map::BuildFullItemPackagePlan(0x100, itemPackage);
    BAHAMUT_REQUIRE(plan.Succeeded(), "modifier-bearing package plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 3, "modifier-bearing package plan should use the inventory-set envelope");

    const bahamut::protocol::SubPacket& listPacket = *plan.entries[1].packet;
    constexpr std::size_t               secondItemModifierFlagOffset =
        bahamut::protocol::map::kInventoryItemRecordSize + 0x29;
    constexpr std::size_t secondItemDurabilityOffset = secondItemModifierFlagOffset + 1;

    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::ItemPackageEntryKind::InventoryListPacket, "modifier-bearing package should keep the inventory row");
    BAHAMUT_REQUIRE(listPacket.payload[secondItemModifierFlagOffset] == 1, "modifier-bearing inventory row should set the modifier flag");
    BAHAMUT_REQUIRE(ReadUInt32At(listPacket, secondItemDurabilityOffset) == modifiers.durability, "modifier-bearing inventory row should preserve durability");
    BAHAMUT_REQUIRE(plan.entries[2].kind == bahamut::map::ItemPackageEntryKind::InventorySetEndPacket, "modifier-bearing package should close its inventory set");
}

TEST_CASE("Item package planning fails for an unknown package or too many items", "[map][item-package]")
{
    bahamut::map::CharacterItemPackage unknownPackage = MakePackage(0x1234, 1);
    bahamut::map::CharacterItemPackage oversizedPackage =
        MakePackage(bahamut::map::kCharacterItemPackageMeldRequest, 5);

    bahamut::map::ItemPackagePlan unknownPlan =
        bahamut::map::BuildFullItemPackagePlan(0x100, unknownPackage);
    bahamut::map::ItemPackagePlan oversizedPlan =
        bahamut::map::BuildFullItemPackagePlan(0x100, oversizedPackage);

    BAHAMUT_REQUIRE(!unknownPlan.Succeeded(), "unknown item package plan should fail");
    BAHAMUT_REQUIRE(unknownPlan.error == bahamut::map::ItemPackageError::UnknownPackage, "unknown item package plan should preserve error");
    BAHAMUT_REQUIRE(unknownPlan.entries.empty(), "unknown item package plan should not keep entries");
    BAHAMUT_REQUIRE(!oversizedPlan.Succeeded(), "oversized item package plan should fail");
    BAHAMUT_REQUIRE(oversizedPlan.error == bahamut::map::ItemPackageError::TooManyItems, "oversized item package plan should preserve error");
    BAHAMUT_REQUIRE(oversizedPlan.entries.empty(), "oversized item package plan should not keep entries");
}

} // namespace
