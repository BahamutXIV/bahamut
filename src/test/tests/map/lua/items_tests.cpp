#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "lua/items.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "item_id", "name", "category", "max_stack", "sell_price", "is_rare", "is_exclusive", "damage_power", "damage_interval", "main_skill", "weapon_id", "equipment_id", "variant_id", "color_id", "off_hand_weapon_id", "off_hand_equipment_id", "off_hand_variant_id", "equip_point", "durability", "equipment_level", "armor_defense", "param_bonus_type5", "param_bonus_value5", "param_bonus_type6", "param_bonus_value6", "param_bonus_type7", "param_bonus_value7", "param_bonus_type8", "param_bonus_value8", "param_bonus_type9", "param_bonus_value9", "param_bonus_type10", "param_bonus_value10", "level_type", "compatibility", "equip_tribe", "repair_skill", "repair_item", "repair_item_quantity", "repair_level", "repair_license", "equipment_item_id", "kind", "materialize_table", "materia_row_id", "ammo_virtual_damage_power", "param_bonus_type1", "param_bonus_value1", "param_bonus_type2", "param_bonus_value2"
};

Row MakeItemRow(
    std::uint32_t itemId,
    std::string   name,
    std::string   category,
    std::uint32_t maxStack,
    std::int64_t  sellPrice,
    std::uint32_t isRare,
    std::uint32_t isExclusive,
    std::int32_t  mainSkill,
    double        damageInterval = 0.0,
    std::uint16_t damagePower    = 0,
    std::uint32_t durability     = 0,
    std::uint16_t ammoPower      = 0)
{
    return Row{
        static_cast<std::int64_t>(itemId),
        std::move(name),
        std::move(category),
        static_cast<std::int64_t>(maxStack),
        sellPrice,
        static_cast<std::int64_t>(isRare),
        static_cast<std::int64_t>(isExclusive),
        static_cast<std::int64_t>(damagePower),
        damageInterval,
        static_cast<std::int64_t>(mainSkill),
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        static_cast<std::int64_t>(durability),
        static_cast<std::int64_t>(1),
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(ammoPower),
        Cell{},
        Cell{},
        Cell{},
        Cell{}
    };
}

TEST_CASE("Items query loads the consumed columns", "[map][items]")
{
    ScopedFakeDatabase fake;
    Row                gladius = MakeItemRow(
        4030010, "Weathered Gladius", "Sword", 1, 4, 0, 1, 3, 2.9, 7, 87840);
    gladius[10] = static_cast<std::int64_t>(76);
    gladius[11] = static_cast<std::int64_t>(1);
    gladius[12] = static_cast<std::int64_t>(10);
    gladius[17] = static_cast<std::int64_t>(36);
    gladius[21] = static_cast<std::int64_t>(15001);
    gladius[22] = static_cast<std::int64_t>(25);
    gladius[33] = static_cast<std::int64_t>(1);
    gladius[34] = static_cast<std::int64_t>(2131);
    gladius[35] = static_cast<std::int64_t>(29);
    gladius[43] = static_cast<std::int64_t>(2);
    gladius[44] = static_cast<std::int64_t>(1);
    fake.db.enqueueSelect(
        kColumns,
        { MakeItemRow(1000001, "Gil", "Currency", 999999999, 0, 0, 0, 0),
          std::move(gladius) });

    bahamut::map::QueryItems  repository;
    bahamut::map::ItemsResult result = repository.GetItems();

    const bool queriedItems = fake.db.calls.size() == 1 && fake.db.calls[0].query.find("FROM item") != std::string::npos;

    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == 2 && result.entries[0].kind == 0 && result.entries[1].equipmentLevel == 1 && result.entries[1].wornParameterIds[0] == 15001 && result.entries[1].wornParameterValues[0] == 25 && result.entries[1].wornParameterIds[1] == -1 && result.entries[1].armorDefense == 0 && result.entries[1].levelType == 1 && result.entries[1].compatibility == 2131 && result.entries[1].equipTribe == 29 && result.entries[1].materializeTable == 2 && result.entries[1].materiaRowId == 1 && result.entries[0].materializeTable == 0 && result.entries[0].materiaRowId == 0), "item loader should preserve worn pairs and null armor without fabrication");

    BAHAMUT_REQUIRE(result.Succeeded(), "item gamedata load should succeed");
    BAHAMUT_REQUIRE(queriedItems, "item gamedata load should query item once");
    BAHAMUT_REQUIRE(result.entries.size() == 2, "item gamedata load should keep both rows");
    BAHAMUT_REQUIRE((result.entries[0].itemId == 1000001 && result.entries[0].name == "Gil" && result.entries[0].category == "Currency" && result.entries[0].maxStack == 999999999U && result.entries[0].sellPrice == 0 && !result.entries[0].isRare && !result.entries[0].isExclusive && result.entries[0].mainSkill == 0 && result.entries[0].durability == 0U && result.entries[0].weaponDamagePower == 0U && result.entries[0].damageIntervalMs == 0U && result.entries[0].PackedGraphic() == 0U), "item gamedata load should map a nonweapon row with no weapon damage or graphic");
    BAHAMUT_REQUIRE((result.entries[1].itemId == 4030010 && result.entries[1].name == "Weathered Gladius" && result.entries[1].category == "Sword" && result.entries[1].maxStack == 1U && result.entries[1].sellPrice == 4 && !result.entries[1].isRare && result.entries[1].isExclusive && result.entries[1].mainSkill == 3 && result.entries[1].equipPoint == 36 && result.entries[1].durability == 87840U && result.entries[1].weaponDamagePower == 7U && result.entries[1].damageIntervalMs == 2900U && result.entries[1].PackedGraphic() == bahamut::map::PackItemGraphic(76, 1, 10, 0)), "item gamedata load should normalize weapon combat, durability, and graphic fields");
}

TEST_CASE("Items query loads bow ammo damage and zero for other rows", "[map][items]")
{
    ScopedFakeDatabase fake;
    Row                bow = MakeItemRow(4070001, "Short Bow", "Bow", 1, 4, 0, 0, 7, 3.0, 46, 0, 23);
    // A left-joined nonweapon and a null sheet value both load as no ammo.
    Row sword = MakeItemRow(4030010, "Weathered Gladius", "Sword", 1, 4, 0, 0, 3, 2.9, 7, 0);
    Row gil   = MakeItemRow(1000001, "Gil", "Currency", 999999999, 0, 0, 0, 0);
    gil[45]   = Cell{};
    fake.db.enqueueSelect(kColumns, { std::move(bow), std::move(sword), std::move(gil) });

    bahamut::map::ItemsResult result = bahamut::map::QueryItems{}.GetItems();
    BAHAMUT_REQUIRE((fake.db.calls.size() == 1 && fake.db.calls[0].query.find("weapon.ammo_virtual_damage_power") != std::string::npos), "item query should select the weapon ammo damage");
    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == 3), "ammo fixture rows should load");
    BAHAMUT_REQUIRE((result.entries[0].weaponDamagePower == 46U && result.entries[0].ammoVirtualDamagePower == 23U), "a bow should carry its sheet ammo damage");
    BAHAMUT_REQUIRE((result.entries[1].ammoVirtualDamagePower == 0U && result.entries[2].ammoVirtualDamagePower == 0U), "a weapon without ammo and a nonweapon should load no ammo damage");
}

TEST_CASE("Items query loads the conditional equipment pairs", "[map][items]")
{
    ScopedFakeDatabase fake;
    Row                shield = MakeItemRow(4100805, "Storm Sergeant's Hoplon", "Normal/ShieldItem", 1, 1, 1, 1, 10);
    shield[46]                = static_cast<std::int64_t>(16010);
    shield[47]                = static_cast<std::int64_t>(1);
    shield[48]                = static_cast<std::int64_t>(15001);
    shield[49]                = static_cast<std::int64_t>(100);
    fake.db.enqueueSelect(
        kColumns,
        { std::move(shield), MakeItemRow(4100806, "Plain Shield", "Normal/ShieldItem", 1, 1, 0, 0, 10) });

    bahamut::map::ItemsResult result = bahamut::map::QueryItems{}.GetItems();
    BAHAMUT_REQUIRE((fake.db.calls.size() == 1 && fake.db.calls[0].query.find("equipment.param_bonus_type1") != std::string::npos), "item query should select the condition pair");
    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == 2), "conditional fixture rows should load");
    BAHAMUT_REQUIRE((result.entries[0].conditionId == 16010 && result.entries[0].conditionValue == 1 && result.entries[0].conditionalParameterId == 15001 && result.entries[0].conditionalParameterValue == 100), "both conditional pairs should load");
    BAHAMUT_REQUIRE((result.entries[1].conditionId == -1 && result.entries[1].conditionValue == 0 && result.entries[1].conditionalParameterId == -1 && result.entries[1].conditionalParameterValue == 0), "NULL conditional cells should read as no condition");
}

// The off-hand graphic columns live on item_graphics and are NULL for an item
// that authors no off-hand model, which reads as no off-hand graphic.
TEST_CASE("Items query reads the off-hand graphic from item graphics", "[map][items]")
{
    ScopedFakeDatabase fake;
    Row                hora = MakeItemRow(4020002, "Weathered Hora", "Fist", 1, 4, 0, 0, 1);
    hora[10]                = static_cast<std::int64_t>(58);
    hora[11]                = static_cast<std::int64_t>(1);
    hora[12]                = static_cast<std::int64_t>(10);
    hora[14]                = static_cast<std::int64_t>(59);
    hora[15]                = static_cast<std::int64_t>(1);
    hora[16]                = static_cast<std::int64_t>(10);
    Row gladius             = MakeItemRow(4030010, "Weathered Gladius", "Sword", 1, 4, 0, 0, 3);
    gladius[10]             = static_cast<std::int64_t>(76);
    gladius[11]             = static_cast<std::int64_t>(1);
    gladius[12]             = static_cast<std::int64_t>(10);
    fake.db.enqueueSelect(kColumns, { std::move(hora), std::move(gladius) });

    bahamut::map::ItemsResult result = bahamut::map::QueryItems{}.GetItems();
    const std::string         query  = fake.db.calls.empty() ? std::string() : fake.db.calls[0].query;
    BAHAMUT_REQUIRE((query.find("item_graphics.off_hand_weapon_id") != std::string::npos && query.find("item_graphics_extra") == std::string::npos), "off-hand graphics should come from item_graphics");
    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == 2), "off-hand fixture rows should load");
    BAHAMUT_REQUIRE((result.entries[0].extraGraphicWeaponId == 59U && result.entries[0].extraGraphicEquipmentId == 1U && result.entries[0].extraGraphicVariantId == 10U), "an item with off-hand columns should read them");
    BAHAMUT_REQUIRE((result.entries[1].graphicWeaponId == 76U && result.entries[1].extraGraphicWeaponId == 0U && result.entries[1].extraGraphicEquipmentId == 0U && result.entries[1].extraGraphicVariantId == 0U), "an item with NULL off-hand columns should read as no off-hand graphic");
}

TEST_CASE("Items query loads rarity and item level", "[map][items]")
{
    ScopedFakeDatabase       fake;
    std::vector<std::string> columns = kColumns;
    columns.push_back("rarity");
    Row ore = MakeItemRow(10003000, "Iron Ore", "Normal/Material", 99, 12, 0, 0, 0);
    ore[19] = static_cast<std::int64_t>(17);
    ore.push_back(static_cast<std::int64_t>(3));
    fake.db.enqueueSelect(columns, { std::move(ore) });

    bahamut::map::ItemsResult result = bahamut::map::QueryItems{}.GetItems();
    BAHAMUT_REQUIRE((fake.db.calls.size() == 1 && fake.db.calls[0].query.find("item.rarity") != std::string::npos), "item query should select the rarity column");
    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == 1 && result.entries[0].rarity == 3 && result.entries[0].equipmentLevel == 17), "the item loader should keep rarity beside the item level");
}

TEST_CASE("Items query loads authoritative kinds", "[map][items]")
{
    ScopedFakeDatabase fake;
    Row                sledgehammer = MakeItemRow(
        7010101, "Dated Bronze Sledgehammer", "Normal/ToolItem", 1, 0, 0, 0, 39);
    Row scythe = MakeItemRow(
        7020101, "Dated Bronze Scythe", "Normal/ToolItem", 1, 0, 0, 0, 40);
    Row gig = MakeItemRow(
        7030101, "Dated Bronze Gig", "Normal/ToolItem", 1, 0, 0, 0, 41);
    sledgehammer[42] = static_cast<std::int64_t>(6104);
    scythe[42]       = static_cast<std::int64_t>(6106);
    gig[42]          = static_cast<std::int64_t>(6108);
    fake.db.enqueueSelect(
        kColumns,
        { std::move(sledgehammer), std::move(scythe), std::move(gig) });

    bahamut::map::ItemsResult result = bahamut::map::QueryItems{}.GetItems();
    BAHAMUT_REQUIRE((fake.db.calls.size() == 1 && fake.db.calls[0].query.find("item.kind") != std::string::npos), "item query should select the authoritative kind column");
    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == 3), "offhand tool catalog rows should load");
    BAHAMUT_REQUIRE((result.entries[0].itemId == 7010101 && result.entries[0].kind == 6104 && result.entries[1].itemId == 7020101 && result.entries[1].kind == 6106 && result.entries[2].itemId == 7030101 && result.entries[2].kind == 6108), "offhand tools should preserve their distinct catalog kinds");
}

TEST_CASE("Items query rejects a null or out-of-range kind", "[map][items]")
{
    const std::vector<Cell> invalidKinds = {
        Cell{},
        static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max()) + 1,
        static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::min()) - 1
    };
    for (const Cell& kind : invalidKinds)
    {
        ScopedFakeDatabase fake;
        Row                row = MakeItemRow(
            7010101, "Dated Bronze Sledgehammer", "Normal/ToolItem", 1, 0, 0, 0, 39);
        row[42] = kind;
        fake.db.enqueueSelect(
            kColumns,
            { MakeItemRow(1000001, "Gil", "Currency", 999999999, 0, 0, 0, 0),
              std::move(row) });

        bahamut::map::ItemsResult result = bahamut::map::QueryItems{}.GetItems();
        BAHAMUT_REQUIRE((!result.Succeeded() && result.error == bahamut::map::ItemsError::InvalidRow && result.entries.empty()), "a null or out-of-range kind should reject the complete item load");
    }
}

TEST_CASE("Items query reports a query failure", "[map][items]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);
    bahamut::map::QueryItems  repository;
    bahamut::map::ItemsResult result = repository.GetItems();

    BAHAMUT_REQUIRE(!result.Succeeded(), "item gamedata query failure should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ItemsError::QueryFailed, "item gamedata query failure should report QueryFailed");
    BAHAMUT_REQUIRE(result.entries.empty(), "item gamedata query failure should yield no entries");
}

TEST_CASE("Items query loads named equipment restriction metadata", "[map][items]")
{
    ScopedFakeDatabase fake;
    Row                hammer = MakeItemRow(
        6020004,
        "Bronze Cross-pein Hammer",
        "Normal/ToolItem",
        1,
        900,
        0,
        0,
        30,
        0.0,
        0,
        97600);
    hammer[17] = static_cast<std::int64_t>(39);
    hammer[19] = static_cast<std::int64_t>(8);
    hammer[33] = static_cast<std::int64_t>(1);
    hammer[34] = static_cast<std::int64_t>(2138);
    hammer[35] = static_cast<std::int64_t>(29);
    hammer[36] = static_cast<std::int64_t>(30);
    hammer[37] = static_cast<std::int64_t>(10013001);
    hammer[38] = static_cast<std::int64_t>(1);
    hammer[39] = static_cast<std::int64_t>(1);
    hammer[40] = static_cast<std::int64_t>(0);
    hammer[41] = static_cast<std::int64_t>(6020004);

    Row shield = MakeItemRow(
        4100810,
        "Holy Shield",
        "Normal/ShieldItem",
        1,
        0,
        1,
        1,
        10);
    shield[17] = static_cast<std::int64_t>(2);
    shield[19] = static_cast<std::int64_t>(50);
    shield[33] = static_cast<std::int64_t>(1);
    shield[34] = static_cast<std::int64_t>(2120);
    shield[35] = static_cast<std::int64_t>(29);

    Row tabard = MakeItemRow(
        8031120,
        "Weathered Tabard",
        "Normal/StandardItem",
        1,
        0,
        1,
        1,
        0);
    tabard[17] = static_cast<std::int64_t>(11);
    tabard[33] = static_cast<std::int64_t>(0);
    tabard[34] = static_cast<std::int64_t>(1004);
    tabard[35] = static_cast<std::int64_t>(29);

    Row curtana = MakeItemRow(
        4030602,
        "Curtana",
        "Normal/StandardItem",
        1,
        0,
        1,
        1,
        3);
    curtana[17] = static_cast<std::int64_t>(36);
    curtana[19] = static_cast<std::int64_t>(50);
    curtana[33] = static_cast<std::int64_t>(1);
    curtana[34] = static_cast<std::int64_t>(2120);
    curtana[35] = static_cast<std::int64_t>(29);

    Row coronet = MakeItemRow(
        8013501,
        "Gallant Coronet",
        "Normal/StandardItem",
        1,
        0,
        1,
        1,
        0);
    coronet[17] = static_cast<std::int64_t>(9);
    coronet[19] = static_cast<std::int64_t>(49);
    coronet[33] = static_cast<std::int64_t>(1);
    coronet[34] = static_cast<std::int64_t>(2120);
    coronet[35] = static_cast<std::int64_t>(29);

    Row summerTop = MakeItemRow(
        8032401,
        "Red Summer Top",
        "Normal/StandardItem",
        1,
        0,
        1,
        1,
        0);
    summerTop[17] = static_cast<std::int64_t>(10);
    summerTop[36] = static_cast<std::int64_t>(0);
    summerTop[37] = static_cast<std::int64_t>(0);
    summerTop[38] = static_cast<std::int64_t>(1);

    fake.db.enqueueSelect(
        kColumns,
        { std::move(hammer),
          std::move(shield),
          std::move(tabard),
          std::move(curtana),
          std::move(coronet),
          std::move(summerTop) });

    bahamut::map::QueryItems  repository;
    bahamut::map::ItemsResult result = repository.GetItems();
    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == 6), "named equipment metadata rows should load");
    BAHAMUT_REQUIRE((result.entries[0].itemId == 6020004 && result.entries[0].mainSkill == 30 && result.entries[0].equipmentLevel == 8 && result.entries[0].compatibility == 2138 && result.entries[0].equipTribe == 29 && result.entries[0].repairSkill == 30 && result.entries[0].repairItem == 10013001 && result.entries[0].repairItemQuantity == 1 && result.entries[0].isEquipment && result.entries[0].isRepairable && result.entries[0].repairLevel == 1 && result.entries[0].repairLicense == 0), "Bronze Cross-pein Hammer should retain tool metadata");
    BAHAMUT_REQUIRE((result.entries[1].itemId == 4100810 && result.entries[1].mainSkill == 10 && result.entries[1].equipPoint == 2 && result.entries[1].equipmentLevel == 50 && result.entries[1].compatibility == 2120), "Holy Shield should retain shield compatibility metadata");
    BAHAMUT_REQUIRE((result.entries[2].itemId == 8031120 && result.entries[2].equipPoint == 11 && result.entries[2].compatibility == 1004 && result.entries[2].equipTribe == 29), "Weathered Tabard should retain common gear metadata");
    BAHAMUT_REQUIRE((result.entries[3].itemId == 4030602 && result.entries[3].mainSkill == 3 && result.entries[3].compatibility == 2120), "Curtana should retain Gladiator compatibility metadata");
    BAHAMUT_REQUIRE((result.entries[4].itemId == 8013501 && result.entries[4].equipmentLevel == 49 && result.entries[4].compatibility == 2120), "Gallant Coronet should retain Paladin compatibility metadata");
    BAHAMUT_REQUIRE((result.entries[5].itemId == 8032401 && result.entries[5].repairItemQuantity == 1 && !result.entries[5].isRepairable), "repair quantity without a skill and material should not claim eligibility");
}

TEST_CASE("Items query rejects an invalid row", "[map][items]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeItemRow(1000001, "Gil", "Currency", 999999999, 0, 0, 0, 0);
    row[9]                 = Cell{};
    fake.db.enqueueSelect(kColumns, { row });
    bahamut::map::QueryItems  repository;
    bahamut::map::ItemsResult result = repository.GetItems();

    BAHAMUT_REQUIRE(!result.Succeeded(), "item gamedata invalid row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ItemsError::InvalidRow, "item gamedata invalid row should report InvalidRow");
}

TEST_CASE("Item repair eligibility requires complete repair metadata", "[map][items]")
{
    ScopedFakeDatabase fake;
    Row                stackable = MakeItemRow(
        9000001, "Stackable Repair Item", "Normal/StandardItem", 99, 0, 0, 0, 0, 0.0, 0, 1000);
    Row noDurability = MakeItemRow(
        9000002, "Zero Durability Item", "Normal/StandardItem", 1, 0, 0, 0, 0);
    Row excessiveMaterial = MakeItemRow(
        9000003, "Excessive Repair Item", "Normal/StandardItem", 1, 0, 0, 0, 0, 0.0, 0, 1000);
    Row nonEquipment = MakeItemRow(
        9000004, "Non-equipment Repair Item", "Normal/StandardItem", 1, 0, 0, 0, 0, 0.0, 0, 1000);
    for (Row* row : { &stackable, &noDurability, &excessiveMaterial, &nonEquipment })
    {
        (*row)[36] = static_cast<std::int64_t>(30);
        (*row)[37] = static_cast<std::int64_t>(10013001);
        (*row)[38] = static_cast<std::int64_t>(1);
    }
    for (Row* row : { &stackable, &noDurability, &excessiveMaterial })
    {
        (*row)[41] = (*row)[0];
    }
    excessiveMaterial[38] = static_cast<std::int64_t>(9);
    fake.db.enqueueSelect(
        kColumns,
        { std::move(stackable),
          std::move(noDurability),
          std::move(excessiveMaterial),
          std::move(nonEquipment) });

    bahamut::map::QueryItems  repository;
    bahamut::map::ItemsResult result = repository.GetItems();

    BAHAMUT_REQUIRE((result.Succeeded() && result.entries.size() == 4), "repair eligibility fixture rows should load");
    BAHAMUT_REQUIRE(!result.entries[0].isRepairable, "a stackable row should not be repairable");
    BAHAMUT_REQUIRE(!result.entries[1].isRepairable, "a row without positive durability should not be repairable");
    BAHAMUT_REQUIRE(!result.entries[2].isRepairable, "repair material counts above eight should not be repairable");
    BAHAMUT_REQUIRE((!result.entries[3].isEquipment && !result.entries[3].isRepairable), "a non-equipment row should not be repairable");
}

} // namespace
