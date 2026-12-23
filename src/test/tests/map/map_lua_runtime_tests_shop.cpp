#include "harness/require.h"
#include "map_lua_runtime_tests_common.h"

#include "map_settings.h"
#include <catch2/catch_test_macros.hpp>
#include <sol/sol.hpp>

using namespace bahamut::test::map_lua_runtime;

// Helpers below are used by this domain only, so they carry internal
// linkage; anything a second domain needs lives in
// map_lua_runtime_tests_common.h instead of being copied here.

static std::filesystem::path ItemDataScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_item_data";
}

static std::filesystem::path GuildleveDataScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_guildleve_data";
}

static std::filesystem::path ShopPurchaseScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_shop_purchase";
}

static std::filesystem::path ShopSellScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_shop_sell";
}

static std::filesystem::path RetainerBellScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_retainer_bell";
}

static bahamut::map::MapSession MakeShopPurchaseSession(
    std::uint32_t gilQuantity,
    std::uint16_t normalItemCount)
{
    bahamut::map::MapSession session = MakeSession();
    session.character->itemPackages.clear();

    bahamut::map::CharacterItemPackage normalPackage;
    normalPackage.packageId = bahamut::map::kCharacterItemPackageNormal;
    for (std::uint16_t index = 0; index < normalItemCount; ++index)
    {
        normalPackage.items.push_back(
            MakeInventoryItem(
                0x500000 + index,
                9000000 + index,
                1));
    }
    session.character->itemPackages.push_back(std::move(normalPackage));

    bahamut::map::CharacterItemPackage currencyPackage;
    currencyPackage.packageId = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    if (gilQuantity > 0)
    {
        currencyPackage.items.push_back(
            MakeInventoryItem(0x600000, 1000001, gilQuantity));
    }
    session.character->itemPackages.push_back(std::move(currencyPackage));

    return session;
}

static bahamut::map::MapSession MakeFullCurrencySellSession(std::uint32_t existingGil)
{
    bahamut::map::MapSession session = MakeSession();
    session.character->itemPackages.clear();

    bahamut::map::CharacterItemPackage normalPackage;
    normalPackage.packageId = bahamut::map::kCharacterItemPackageNormal;
    normalPackage.items.push_back(MakeInventoryItem(0x500000, 8040001, 2));
    session.character->itemPackages.push_back(std::move(normalPackage));

    bahamut::map::CharacterItemPackage currencyPackage;
    currencyPackage.packageId = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    const std::uint16_t capacity =
        bahamut::map::GetCharacterItemPackageCapacity(
            bahamut::map::kCharacterItemPackageCurrencyCrystals)
            .value_or(0);
    currencyPackage.items.push_back(MakeInventoryItem(0x600000, 1000001, existingGil));
    for (std::uint16_t index = 1; index < capacity; ++index)
    {
        currencyPackage.items.push_back(
            MakeInventoryItem(0x600000U + index, 1000100U + index, 1));
    }
    session.character->itemPackages.push_back(std::move(currencyPackage));

    return session;
}

static bahamut::map::MapLuaStaticActorEntry MakeRetainerBellActor(std::uint32_t actorId)
{
    return bahamut::map::MapLuaStaticActorEntry{
        actorId,
        "RetainerBell",
        1200027,
        "chara/npc/object/RetainerFurniture",
        "RetainerFurniture"
    };
}

static bahamut::map::MapLuaStaticActorEntry MakeOrdinaryRetainerActor(std::uint32_t actorId)
{
    return bahamut::map::MapLuaStaticActorEntry{
        actorId,
        "myretainer",
        3001101,
        "chara/npc/retainer/OrdinaryRetainer",
        "OrdinaryRetainer"
    };
}

TEST_CASE("Lua host runtime exposes item data", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost         host(ItemDataScriptsRoot());
    bahamut::map::MapLuaItemEntry gil;
    gil.itemId                                                   = 1000001;
    gil.name                                                     = "Gil";
    gil.category                                                 = "Money/MoneyStandard";
    gil.maxStack                                                 = 999999999;
    gil.durability                                               = 1000;
    gil.equipmentLevel                                           = 30;
    gil.isRepairable                                             = true;
    const std::vector<bahamut::map::MapLuaItemEntry> itemEntries = { gil };
    bahamut::map::LuaHostMapRuntime                  runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        itemEntries);

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    std::optional<std::string> name =
        host.GetGlobalString("ITEM_DATA_GIL_NAME");
    std::optional<std::string> category =
        host.GetGlobalString("ITEM_DATA_GIL_CATEGORY");
    std::optional<double> maxStack =
        host.GetGlobalNumber("ITEM_DATA_GIL_MAX_STACK");
    std::optional<double> sellPrice =
        host.GetGlobalNumber("ITEM_DATA_GIL_SELL_PRICE");
    std::optional<double> rare =
        host.GetGlobalNumber("ITEM_DATA_GIL_RARE");
    std::optional<double> exclusive =
        host.GetGlobalNumber("ITEM_DATA_GIL_EXCLUSIVE");
    std::optional<double> durability =
        host.GetGlobalNumber("ITEM_DATA_GIL_DURABILITY");
    std::optional<double> equipmentLevel =
        host.GetGlobalNumber("ITEM_DATA_GIL_EQUIPMENT_LEVEL");
    std::optional<double> repairable =
        host.GetGlobalNumber("ITEM_DATA_GIL_REPAIRABLE");
    std::optional<double> missingWasNil =
        host.GetGlobalNumber("ITEM_DATA_MISSING_WAS_NIL");
    const std::optional<bahamut::map::MapLuaItemEntry> nativeLookup =
        runtime.FindItemData(1000001);

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call item data fixture");
    BAHAMUT_REQUIRE((name.has_value() && *name == "Gil"), "LuaHost map runtime should expose item name");
    BAHAMUT_REQUIRE((category.has_value() && *category == "Money/MoneyStandard"), "LuaHost map runtime should expose item category");
    BAHAMUT_REQUIRE((maxStack.has_value() && *maxStack == 999999999.0), "LuaHost map runtime should expose item max stack");
    BAHAMUT_REQUIRE((sellPrice.has_value() && *sellPrice == 0.0), "LuaHost map runtime should expose item sell price");
    BAHAMUT_REQUIRE((rare.has_value() && *rare == 0.0), "LuaHost map runtime should expose item rare flag");
    BAHAMUT_REQUIRE((exclusive.has_value() && *exclusive == 0.0), "LuaHost map runtime should expose item exclusive flag");
    BAHAMUT_REQUIRE((durability.has_value() && *durability == 1000.0 && equipmentLevel.has_value() && *equipmentLevel == 30.0), "LuaHost map runtime should expose repair condition metadata");
    BAHAMUT_REQUIRE((repairable.has_value() && *repairable == 1.0), "LuaHost map runtime should expose repair eligibility");
    BAHAMUT_REQUIRE((missingWasNil.has_value() && *missingWasNil == 1.0), "LuaHost map runtime should return nil for missing item data");
    BAHAMUT_REQUIRE((nativeLookup.has_value() && nativeLookup->maxStack == 999999999), "LuaHost map runtime should expose item metadata to authoritative operation");
}

TEST_CASE("Lua host runtime exposes Guildleve data", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost              host(GuildleveDataScriptsRoot());
    bahamut::map::MapLuaGuildleveEntry guildleve;
    guildleve.guildleveId                                            = 12487;
    guildleve.classType                                              = 1;
    guildleve.location                                               = 2;
    guildleve.level                                                  = 30;
    guildleve.aetheryte                                              = 1280067;
    guildleve.plateId                                                = 20023;
    guildleve.borderId                                               = 20005;
    guildleve.objective                                              = 10051;
    guildleve.partyRecommended                                       = 0;
    guildleve.targetLocation                                         = 0;
    guildleve.authority                                              = 40062;
    guildleve.timeLimit                                              = 30;
    guildleve.skill                                                  = 0;
    guildleve.favorCount                                             = 10;
    guildleve.aim1                                                   = 3;
    guildleve.aim2                                                   = 3;
    guildleve.item1                                                  = 12000003;
    guildleve.item2                                                  = 12000001;
    guildleve.item4                                                  = 12000004;
    const std::vector<bahamut::map::MapLuaGuildleveEntry> guildleves = {
        guildleve
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaItemEntry>{},
        std::vector<bahamut::map::MapLuaZoneEntry>{},
        std::vector<std::int32_t>{},
        std::vector<bahamut::map::MapContentBattleSpawnPoint>{},
        guildleves);

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapLuaRuntimeStatus login   = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call Guildleve data fixture");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_ID") == 12487.0, "Guildleve lookup should expose its id");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_CLASS_TYPE") == 1.0, "Guildleve lookup should expose its class type");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_LOCATION") == 2.0, "Guildleve lookup should expose its location");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_LEVEL") == 30.0, "Guildleve lookup should expose its level");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_AETHERYTE") == 1280067.0, "Guildleve lookup should expose its aetheryte");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_PLATE_ID") == 20023.0, "Guildleve lookup should expose its plate id");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_BORDER_ID") == 20005.0, "Guildleve lookup should expose its border id");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_OBJECTIVE") == 10051.0, "Guildleve lookup should expose its objective");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_PARTY_RECOMMENDED") == 0.0, "Guildleve lookup should expose its party recommendation");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_TARGET_LOCATION") == 0.0, "Guildleve lookup should expose its target location");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_AUTHORITY") == 40062.0, "Guildleve lookup should expose its authority");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_TIME_LIMIT") == 30.0, "Guildleve lookup should expose its time limit");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_SKILL") == 0.0, "Guildleve lookup should expose its skill");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_FAVOR_COUNT") == 10.0, "Guildleve lookup should expose its favor count");
    BAHAMUT_REQUIRE((host.GetGlobalNumber("GUILDLEVE_DATA_AIM1") == 3.0 && host.GetGlobalNumber("GUILDLEVE_DATA_AIM2") == 3.0 && host.GetGlobalNumber("GUILDLEVE_DATA_AIM3") == 0.0 && host.GetGlobalNumber("GUILDLEVE_DATA_AIM4") == 0.0), "Guildleve lookup should expose all aim counts");
    BAHAMUT_REQUIRE((host.GetGlobalNumber("GUILDLEVE_DATA_ITEM1") == 12000003.0 && host.GetGlobalNumber("GUILDLEVE_DATA_ITEM2") == 12000001.0 && host.GetGlobalNumber("GUILDLEVE_DATA_ITEM3") == 0.0 && host.GetGlobalNumber("GUILDLEVE_DATA_ITEM4") == 12000004.0), "Guildleve lookup should expose all item ids");
    BAHAMUT_REQUIRE((host.GetGlobalNumber("GUILDLEVE_DATA_MOB1") == 0.0 && host.GetGlobalNumber("GUILDLEVE_DATA_MOB2") == 0.0 && host.GetGlobalNumber("GUILDLEVE_DATA_MOB3") == 0.0 && host.GetGlobalNumber("GUILDLEVE_DATA_MOB4") == 0.0), "Guildleve lookup should expose all mob ids");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_MISSING_NIL") == 1.0, "Guildleve lookup should return nil for an unknown id");
    BAHAMUT_REQUIRE(host.GetGlobalNumber("GUILDLEVE_DATA_NONNUMBER_NIL") == 1.0, "Guildleve lookup should reject a non-number id");
}

TEST_CASE("Lua host runtime routes a successful shop purchase", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost           host(ShopPurchaseScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession          session = MakeShopPurchaseSession(100, 0);
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    std::optional<double> initialGil =
        host.GetGlobalNumber("SHOP_PURCHASE_INITIAL_GIL");
    std::optional<double> hasGil =
        host.GetGlobalNumber("SHOP_PURCHASE_HAS_GIL");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call shop purchase fixture");
    BAHAMUT_REQUIRE((initialGil.has_value() && *initialGil == 100.0), "LuaHost map runtime should expose package item quantity");
    BAHAMUT_REQUIRE((hasGil.has_value() && *hasGil == 1.0), "LuaHost map runtime should expose package HasItem success");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 2, "LuaHost map runtime should capture one purchase intent and its message");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackagePurchaseItem, "LuaHost map runtime should capture the purchase as one debit-and-add intent");
    BAHAMUT_REQUIRE(login.runtimeActions[0].itemPackageId == bahamut::map::kCharacterItemPackageNormal, "LuaHost map runtime should capture purchase location");
    BAHAMUT_REQUIRE(login.runtimeActions[0].itemId == 8040001, "LuaHost map runtime should capture purchased item id");
    BAHAMUT_REQUIRE(login.runtimeActions[0].quantity == 2, "LuaHost map runtime should capture purchase quantity");
    BAHAMUT_REQUIRE(login.runtimeActions[0].quality == 1, "LuaHost map runtime should capture purchase quality");
    BAHAMUT_REQUIRE(login.runtimeActions[0].purchaseCurrencyItemId == 1000001, "LuaHost map runtime should capture gil as the purchase currency");
    BAHAMUT_REQUIRE(login.runtimeActions[0].purchasePrice == 25, "LuaHost map runtime should capture purchase price");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost map runtime should capture purchase success message");
    BAHAMUT_REQUIRE(login.runtimeActions[1].textOwnerActorId == bahamut::map::kWorldMasterActorId, "LuaHost map runtime should capture world-master purchase sender");
    BAHAMUT_REQUIRE(login.runtimeActions[1].textId == 25061, "LuaHost map runtime should capture gil purchase text id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].luaParams.size() == 4, "LuaHost map runtime should capture purchase message params");
    BAHAMUT_REQUIRE(login.runtimeActions[1].luaParams[0].numberValue == 8040001.0, "LuaHost map runtime should capture purchase message item param");
    BAHAMUT_REQUIRE(login.runtimeActions[1].luaParams[3].numberValue == 25.0, "LuaHost map runtime should capture purchase message price param");
}

TEST_CASE("Lua host runtime refuses a shop purchase with insufficient gil", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost           host(ShopPurchaseScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession          session = MakeShopPurchaseSession(10, 0);
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    std::optional<double> hasGil =
        host.GetGlobalNumber("SHOP_PURCHASE_HAS_GIL");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call insufficient-gil fixture");
    BAHAMUT_REQUIRE((hasGil.has_value() && *hasGil == 0.0), "LuaHost map runtime should expose package HasItem failure");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 1, "LuaHost map runtime should skip operations for insufficient gil");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost map runtime should capture insufficient-gil message");
    BAHAMUT_REQUIRE(login.runtimeActions[0].textOwnerActorId == bahamut::map::kWorldMasterActorId, "LuaHost map runtime should capture insufficient-gil sender");
    BAHAMUT_REQUIRE(login.runtimeActions[0].textId == 25065, "LuaHost map runtime should capture insufficient-gil text id");
}

TEST_CASE("Lua host runtime refuses a shop purchase with a full inventory", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost           host(ShopPurchaseScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    const std::uint16_t normalCapacity =
        bahamut::map::GetCharacterItemPackageCapacity(
            bahamut::map::kCharacterItemPackageNormal)
            .value_or(200);
    bahamut::map::MapSession          session = MakeShopPurchaseSession(100, normalCapacity);
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call full-inventory fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 1, "LuaHost map runtime should skip operations for full inventory");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost map runtime should capture full-inventory message");
    BAHAMUT_REQUIRE(login.runtimeActions[0].textOwnerActorId == bahamut::map::kWorldMasterActorId, "LuaHost map runtime should capture full-inventory sender");
    BAHAMUT_REQUIRE(login.runtimeActions[0].textId == 60022, "LuaHost map runtime should capture full-inventory text id");
}

TEST_CASE("Lua host runtime refuses a unique shop item the player already owns", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost                            host(ShopPurchaseScriptsRoot());
    const std::vector<bahamut::map::MapLuaItemEntry> items = {
        { 8040001, "unique test item", "weapon", 1, 25, true, false }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        items);

    bahamut::map::MapSession session = MakeShopPurchaseSession(100, 0);
    session.character->itemPackages[0].items.push_back(
        MakeInventoryItem(0x500000, 8040001, 1, 2));
    const bahamut::map::MapLuaRuntimeStatus login = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");
    const std::optional<double> rare = host.GetGlobalNumber("SHOP_PURCHASE_ITEM_RARE");
    const std::optional<double> existingItem =
        host.GetGlobalNumber("SHOP_PURCHASE_EXISTING_ITEM");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call unique shop fixture");
    BAHAMUT_REQUIRE((rare.has_value() && *rare == 1.0), "unique shop fixture should resolve rare item metadata");
    BAHAMUT_REQUIRE((existingItem.has_value() && *existingItem == 1.0), "unique shop fixture should expose the existing item");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 1, "unique shop rejection should emit only the duplicate message");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "unique shop rejection should not record a purchase");
    BAHAMUT_REQUIRE(login.runtimeActions[0].textId == 40279, "unique shop rejection should send the duplicate message");
    BAHAMUT_REQUIRE(session.character->itemPackages[1].items[0].quantity == 100, "unique shop rejection should leave currency unchanged");
}

TEST_CASE("Lua host runtime routes an exclusive stack shop purchase", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost                            host(ShopPurchaseScriptsRoot());
    const std::vector<bahamut::map::MapLuaItemEntry> items = {
        { 8040001, "exclusive stack test item", "material", 99, 25, false, true }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        items);

    bahamut::map::MapSession session = MakeShopPurchaseSession(100, 0);
    session.character->itemPackages[0].items.push_back(
        MakeInventoryItem(0x500000, 8040001, 1, 1));
    const bahamut::map::MapLuaRuntimeStatus login = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call exclusive stack shop fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 2, "exclusive non-rare purchase should record one purchase and a message");
    BAHAMUT_REQUIRE((login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackagePurchaseItem && login.runtimeActions[0].itemId == 8040001 && login.runtimeActions[0].quantity == 2), "exclusive non-rare purchase should record the stackable grant");
    BAHAMUT_REQUIRE((login.runtimeActions[0].purchaseCurrencyItemId == 1000001 && login.runtimeActions[0].purchasePrice == 25), "exclusive non-rare purchase should charge currency");
    BAHAMUT_REQUIRE((login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage && login.runtimeActions[1].textId == 25061), "exclusive non-rare purchase should report success");
}

TEST_CASE("Lua host runtime routes a shop sell", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost           host(ShopSellScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession          session = MakeShopSalesmanSession(0, true);
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should call shop sell fixture");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 3, "LuaHost map runtime should capture shop sell actions");
    BAHAMUT_REQUIRE(login.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItemAtSlot, "LuaHost map runtime should capture sell slot removal first");
    BAHAMUT_REQUIRE(login.runtimeActions[0].itemPackageId == bahamut::map::kCharacterItemPackageNormal, "LuaHost map runtime should capture sell normal package");
    BAHAMUT_REQUIRE(login.runtimeActions[0].inventorySlot == 0, "LuaHost map runtime should capture sell slot");
    BAHAMUT_REQUIRE(login.runtimeActions[0].quantity == 2, "LuaHost map runtime should capture sell quantity");
    BAHAMUT_REQUIRE(login.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem, "LuaHost map runtime should capture sell currency add after removal");
    BAHAMUT_REQUIRE(login.runtimeActions[1].itemPackageId == bahamut::map::kCharacterItemPackageCurrencyCrystals, "LuaHost map runtime should capture sell currency package");
    BAHAMUT_REQUIRE(login.runtimeActions[1].itemId == 1000001, "LuaHost map runtime should capture sell currency item id");
    BAHAMUT_REQUIRE(login.runtimeActions[1].quantity == 20, "LuaHost map runtime should capture sell payout");
    BAHAMUT_REQUIRE(login.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage, "LuaHost map runtime should capture sell success message");
    BAHAMUT_REQUIRE(login.runtimeActions[2].textOwnerActorId == bahamut::map::kWorldMasterActorId, "LuaHost map runtime should capture sell message sender");
    BAHAMUT_REQUIRE(login.runtimeActions[2].textId == 25075, "LuaHost map runtime should capture sell text id");
    BAHAMUT_REQUIRE(login.runtimeActions[2].luaParams.size() == 4, "LuaHost map runtime should capture sell message params");
    BAHAMUT_REQUIRE(login.runtimeActions[2].luaParams[0].numberValue == 8040001.0, "LuaHost map runtime should capture sell item param");
    BAHAMUT_REQUIRE(login.runtimeActions[2].luaParams[3].numberValue == 20.0, "LuaHost map runtime should capture sell cost param");
}

TEST_CASE("Lua host runtime credits a sell when the currency package is full", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost           host(ShopSellScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession          session = MakeFullCurrencySellSession(50);
    bahamut::map::MapLuaRuntimeStatus login =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    bool creditedGil = false;
    for (const bahamut::map::MapLuaRuntimeAction& action : login.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem && action.itemPackageId == bahamut::map::kCharacterItemPackageCurrencyCrystals && action.itemId == 1000001 && action.quantity == 20)
        {
            creditedGil = true;
        }
    }

    BAHAMUT_REQUIRE(login.Succeeded(), "LuaHost map runtime should run sell against a full currency package");
    BAHAMUT_REQUIRE(login.runtimeActions.size() == 3, "a full-currency sell should still record removal, credit, and message");
    BAHAMUT_REQUIRE(creditedGil, "a sell must credit gil onto the existing row even when currency is full");
}

TEST_CASE("Lua host runtime calls the PopulaceShopSalesman event", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost                      host(ShopSalesmanScriptsRoot());
    const bahamut::map::MapLuaStaticActorEntry shopActor =
        MakeShopSalesmanActor(bahamut::map::MakeNpcActorId(155, 9));
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallActorHook(
            MakeSession(),
            23001,
            "sea0Field01",
            shopActor,
            "onEventStarted");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call PopulaceShopSalesman fixture");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should mark PopulaceShopSalesman event executed");
    BAHAMUT_REQUIRE(status.scriptPath == "actor_templates/populace/shop/PopulaceShopSalesman", "LuaHost map runtime should report PopulaceShopSalesman base path");
    BAHAMUT_REQUIRE(status.runtimeActions.size() == 1, "LuaHost map runtime should capture first shop client function");
    BAHAMUT_REQUIRE(status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction, "LuaHost map runtime should capture welcomeTalk call");
    BAHAMUT_REQUIRE(status.runtimeActions[0].eventFunctionName == "welcomeTalk", "LuaHost map runtime should preserve welcomeTalk name");
    BAHAMUT_REQUIRE(status.runtimeActions[0].luaParams.size() == 2, "LuaHost map runtime should capture welcomeTalk params");
    BAHAMUT_REQUIRE(status.runtimeActions[0].luaParams[0].numberValue == 2027101.0, "LuaHost map runtime should capture welcome sheet id");
    BAHAMUT_REQUIRE(status.eventCoroutineId != 0, "LuaHost map runtime should retain shop event coroutine");
    BAHAMUT_REQUIRE(status.eventCoroutineActorId == 0x100, "LuaHost map runtime should preserve shop wait player actor");

    if (status.eventCoroutineId != 0)
    {
        static_cast<void>(host.ReleaseCoroutine(status.eventCoroutineId));
    }
}

TEST_CASE("Lua host runtime settles an equipped NPC repair item", "[map][map-lua-runtime-shop]")
{
    constexpr std::uint32_t                    kSelectedItemId = 8011608;
    const bahamut::map::MapLuaStaticActorEntry repairActor{
        bahamut::map::MakeNpcActorId(23001, 19),
        "repairer",
        1000458,
        "chara/npc/populace/PopulaceItemRepairer",
        "PopulaceItemRepairer"
    };

    bahamut::map::MapLuaItemEntry selectedCatalog;
    selectedCatalog.itemId         = kSelectedItemId;
    selectedCatalog.name           = "Selected Repair Item";
    selectedCatalog.category       = "Normal/StandardItem";
    selectedCatalog.maxStack       = 1;
    selectedCatalog.durability     = 1000;
    selectedCatalog.equipmentLevel = 30;
    selectedCatalog.isRepairable   = true;

    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        {},
        { repairActor },
        { selectedCatalog });

    bahamut::map::MapSession session = MakeSession();
    session.character->itemPackages.clear();
    bahamut::map::CharacterItemPackage package;
    package.packageId                             = bahamut::map::kCharacterItemPackageNormal;
    bahamut::map::CharacterInventoryItem first    = MakeInventoryItem(0xA001, 4030013, 1);
    first.modifiers                               = bahamut::map::CharacterItemModifiers{ .durability = 400 };
    bahamut::map::CharacterInventoryItem selected = MakeInventoryItem(8070451008989298689ULL, 8011608, 1);
    selected.modifiers                            = bahamut::map::CharacterItemModifiers{ .durability = 500 };
    package.items                                 = { first, selected };
    session.character->itemPackages.push_back(std::move(package));
    bahamut::map::CharacterItemPackage currency;
    currency.packageId = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    currency.items.push_back(MakeInventoryItem(0x600000, 1000001, 500));
    session.character->itemPackages.push_back(std::move(currency));
    session.character->activeEquipment.entries = {
        { 1, selected.serverItemId, selected.itemId, std::size_t{ 0 } }
    };

    const auto findEventFunction = [](
                                       const bahamut::map::MapLuaRuntimeStatus& status,
                                       std::string_view                         name)
        -> const bahamut::map::MapLuaRuntimeAction*
    {
        const auto found = std::find_if(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [name](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction &&
                       action.eventFunctionName == name;
            });
        return found == status.runtimeActions.end() ? nullptr : &*found;
    };

    bahamut::map::MapLuaRuntimeStatus welcome = runtime.CallActorHook(
        session, 23001, "sea0Field01", repairActor, "onEventStarted");
    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> chooseRepair = {
        LuaRuntimeNumber(1.0)
    };
    bahamut::map::MapLuaRuntimeStatus selection = runtime.ResumeEventCoroutine(
        session,
        23001,
        "sea0Field01",
        welcome.eventCoroutineId,
        chooseRepair);
    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 2> chooseSecondItem = {
        LuaRuntimeNumber(2.0), LuaRuntimeNumber(1.0)
    };
    bahamut::map::MapLuaRuntimeStatus confirmation = runtime.ResumeEventCoroutine(
        session,
        23001,
        "sea0Field01",
        selection.eventCoroutineId,
        chooseSecondItem);
    // confirmRepairItem answers one Boolean.
    std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> acceptQuote{};
    acceptQuote[0].type                       = bahamut::map::MapLuaRuntimeActionArgumentType::Boolean;
    acceptQuote[0].boolValue                  = true;
    bahamut::map::MapLuaRuntimeStatus cleanup = runtime.ResumeEventCoroutine(
        session,
        23001,
        "sea0Field01",
        confirmation.eventCoroutineId,
        acceptQuote);
    const std::vector<bahamut::map::MapLuaRuntimeActionArgument> noArguments;
    bahamut::map::MapLuaRuntimeStatus                            completed = runtime.ResumeEventCoroutine(
        session,
        23001,
        "sea0Field01",
        cleanup.eventCoroutineId,
        noArguments);

    const auto findAction = [](const bahamut::map::MapLuaRuntimeStatus& status,
                               bahamut::map::MapLuaRuntimeActionKind    kind)
    {
        return std::find_if(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [kind](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == kind;
            });
    };
    const bool noEarlyMutation =
        findAction(selection, bahamut::map::MapLuaRuntimeActionKind::ItemPackageRepairItemNpc) ==
            selection.runtimeActions.end() &&
        findAction(confirmation, bahamut::map::MapLuaRuntimeActionKind::ItemPackageRepairItemNpc) ==
            confirmation.runtimeActions.end();
    const auto npcRepair = findAction(
        cleanup, bahamut::map::MapLuaRuntimeActionKind::ItemPackageRepairItemNpc);
    const bool npcRepairTargetsSelection =
        npcRepair != cleanup.runtimeActions.end() &&
        npcRepair->itemPackageId == bahamut::map::kCharacterItemPackageNormal &&
        npcRepair->inventorySlot == 1 && npcRepair->npcRepairQuotes.size() == 1 &&
        npcRepair->npcRepairQuotes.front().serverItemId == selected.serverItemId &&
        npcRepair->npcRepairQuotes.front().itemId == selected.itemId && npcRepair->npcRepairQuotes.front().quantity == 1 &&
        npcRepair->npcRepairQuotes.front().quality == 1 && npcRepair->npcRepairQuotes.front().equipSlot == 1 &&
        npcRepair->npcRepairQuotes.front().classId == session.character->parameters.mainSkill &&
        npcRepair->npcRepairQuotes.front().expectedDurability == 500 && npcRepair->npcRepairQuotes.front().targetDurability == 1000 &&
        npcRepair->npcRepairQuotes.front().gil == 90;
    const auto gilDeduction = findAction(
        cleanup, bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItem);
    const bool oneAtomicIntent = gilDeduction == cleanup.runtimeActions.end() &&
                                 std::count_if(cleanup.runtimeActions.begin(), cleanup.runtimeActions.end(), [](const auto& action)
                                               {
                                                   return action.kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageRepairItemNpc;
                                               }) == 1;

    // Page one: only the equipped off hand has an item, at half condition.
    const bahamut::map::MapLuaRuntimeAction* menu = findEventFunction(selection, "selectItem");
    const bool                               menuShowsGear =
        menu != nullptr && menu->luaParams.size() == 8 && menu->luaParams[5].numberValue == -1.0 &&
        menu->luaParams[6].numberValue == 50.0 && menu->luaParams[7].numberValue == -1.0;

    const bahamut::map::MapLuaRuntimeAction* quote =
        findEventFunction(confirmation, "confirmRepairItem");
    const bool quoteMatches = quote != nullptr && quote->luaParams.size() == 4 &&
                              quote->luaParams[1].numberValue == 90.0 &&
                              quote->luaParams[2].numberValue == kSelectedItemId &&
                              quote->luaParams[3].numberValue == 1.0;

    const auto rejectsCurrentEquipment = [&]()
    {
        bahamut::map::MapLuaRuntimeStatus gatedWelcome = runtime.CallActorHook(
            session, 23001, "sea0Field01", repairActor, "onEventStarted");
        bahamut::map::MapLuaRuntimeStatus gatedSelection = runtime.ResumeEventCoroutine(
            session,
            23001,
            "sea0Field01",
            gatedWelcome.eventCoroutineId,
            chooseRepair);
        bahamut::map::MapLuaRuntimeStatus gatedCleanup = runtime.ResumeEventCoroutine(
            session,
            23001,
            "sea0Field01",
            gatedSelection.eventCoroutineId,
            chooseSecondItem);
        bahamut::map::MapLuaRuntimeStatus gatedCompleted = runtime.ResumeEventCoroutine(
            session,
            23001,
            "sea0Field01",
            gatedCleanup.eventCoroutineId,
            noArguments);
        return gatedWelcome.Succeeded() && gatedSelection.Succeeded() &&
               gatedCleanup.Succeeded() && gatedCompleted.Succeeded() &&
               findEventFunction(gatedCleanup, "confirmRepairItem") == nullptr &&
               findEventFunction(gatedCleanup, "finishTalkTurn") != nullptr;
    };

    session.character->activeEquipment.entries[0].serverItemId = 0xDEAD;
    const bool rejectsStaleIdentity                            = rejectsCurrentEquipment();
    session.character->activeEquipment.entries[0].serverItemId = selected.serverItemId;
    session.character->itemPackages[0].items[1].modifiers.reset();
    const bool rejectsUnknownDurability = rejectsCurrentEquipment();

    BAHAMUT_REQUIRE((welcome.Succeeded() && findEventFunction(welcome, "talkWelcome") != nullptr), "NPC repair should start the retained welcome flow");
    BAHAMUT_REQUIRE((selection.Succeeded() && findEventFunction(selection, "selectItem") != nullptr), "NPC repair should ask the client for a selected equipment row");
    BAHAMUT_REQUIRE((selection.Succeeded() && menuShowsGear), "NPC repair menu should show the equipped conditions");
    BAHAMUT_REQUIRE((confirmation.Succeeded() && quoteMatches), "NPC repair should quote the durably resolved equipped item at its level price");
    BAHAMUT_REQUIRE((cleanup.Succeeded() && findEventFunction(cleanup, "finishTalkTurn") != nullptr), "NPC repair confirmation should enter generic talk cleanup");
    BAHAMUT_REQUIRE((cleanup.Succeeded() && noEarlyMutation), "NPC repair should not mutate before the client accepts the quote");
    BAHAMUT_REQUIRE((cleanup.Succeeded() && npcRepairTargetsSelection), "NPC repair should restore the normal-package slot behind the accepted row");
    BAHAMUT_REQUIRE((cleanup.Succeeded() && oneAtomicIntent), "NPC repair should carry one bound repair and charge intent");
    BAHAMUT_REQUIRE((completed.Succeeded() && std::any_of(completed.runtimeActions.begin(), completed.runtimeActions.end(), [](const bahamut::map::MapLuaRuntimeAction& action)
                                                          {
                                                              return action.kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent;
                                                          })),
                    "NPC repair should end the event after settling repair and tariff");
    BAHAMUT_REQUIRE(rejectsStaleIdentity, "stale equipment identity should skip the quote and complete cleanup");
    BAHAMUT_REQUIRE(rejectsUnknownDurability, "unknown equipped-item durability should skip the quote and complete cleanup");
}

TEST_CASE("Lua host runtime resolves a leading slash class path", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost                host(ShopSalesmanScriptsRoot());
    bahamut::map::MapLuaStaticActorEntry shopActor =
        MakeShopSalesmanActor(bahamut::map::MakeNpcActorId(155, 9));
    shopActor.classPath = "/chara/npc/populace/shop/PopulaceShopSalesman";
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallActorHook(
            MakeSession(),
            23001,
            "sea0Field01",
            shopActor,
            "onEventStarted");

    BAHAMUT_REQUIRE(status.Succeeded(), "LuaHost map runtime should call a rooted-classPath actor hook");
    BAHAMUT_REQUIRE(status.executed, "LuaHost map runtime should execute a rooted-classPath event");
    BAHAMUT_REQUIRE(status.scriptPath == "actor_templates/populace/shop/PopulaceShopSalesman", "a rooted classPath should resolve to the unrooted actor_templates base path");

    if (status.eventCoroutineId != 0)
    {
        static_cast<void>(host.ReleaseCoroutine(status.eventCoroutineId));
    }
}

TEST_CASE("Real AetheryteParent shows the unlocked menu and attunement toast", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    if (session.character.has_value())
    {
        session.character->unlockedAetherytes = { 1280007U, 1280009U };
    }

    const bahamut::map::MapLuaStaticActorEntry aetheryteActor{
        bahamut::map::MakeNpcActorId(23001, 50),
        "aetheryte",
        1280002,
        "chara/npc/object/aetheryte/AetheryteParent",
        "AetheryteParent"
    };

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallActorHook(
            session,
            23001,
            "sea0Field01",
            aetheryteActor,
            "onEventStarted");

    const bahamut::map::MapLuaRuntimeAction* toast = nullptr;
    const bahamut::map::MapLuaRuntimeAction* menu  = nullptr;
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        if (toast == nullptr && action.kind == bahamut::map::MapLuaRuntimeActionKind::SendMessage)
        {
            toast = &action;
        }
        else if (menu == nullptr && action.kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction)
        {
            menu = &action;
        }
    }

    BAHAMUT_REQUIRE(status.Succeeded(), "real AetheryteParent hook should execute without error");
    BAHAMUT_REQUIRE((toast != nullptr && toast->message == "You are now attuned to the aetheryte."), "first touch should send the attunement toast");
    BAHAMUT_REQUIRE((menu != nullptr && menu->eventFunctionName == "eventAetheryteParentSelect"), "AetheryteParent should open the normal menu");
    BAHAMUT_REQUIRE((menu != nullptr && menu->luaParams.size() == 7), "eventAetheryteParentSelect should carry showTeleportOptions/anima/5 gate slots");
    BAHAMUT_REQUIRE((menu != nullptr && menu->luaParams.size() == 7 && menu->luaParams[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::Boolean && menu->luaParams[0].boolValue), "showTeleportOptions should be true once a child node is unlocked");
    BAHAMUT_REQUIRE((menu != nullptr && menu->luaParams.size() == 7 && menu->luaParams[2].numberValue == 1280007.0), "the first unlocked child gate should be 1280007");
    BAHAMUT_REQUIRE((menu != nullptr && menu->luaParams.size() == 7 && menu->luaParams[3].numberValue == 1280009.0), "the second unlocked child gate should be 1280009 (1280008 stays locked)");
    BAHAMUT_REQUIRE((menu != nullptr && menu->luaParams.size() == 7 && menu->luaParams[4].numberValue == 0.0), "an unseeded gate slot should stay 0");

    if (status.eventCoroutineId != 0)
    {
        static_cast<void>(host.ReleaseCoroutine(status.eventCoroutineId));
    }
}

TEST_CASE("Real aetherytes end an abandoned Guildleve", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    const auto runChoiceSix = [&](std::string_view scriptPath,
                                  std::string_view actorName,
                                  std::uint32_t    actorClassId,
                                  std::uint32_t    actorNumber)
    {
        bahamut::map::MapSession session      = MakeSession();
        session.character->unlockedAetherytes = { actorClassId };

        const std::uint32_t directorActorId =
            bahamut::map::MakeDirectorActorId(23001, 0);
        bahamut::map::MapDirectorState director;
        director.directorId = 0;
        director.actorId    = directorActorId;
        director.zoneId     = 23001;
        director.scriptPath = "Guildleve/GuildleveCommon";
        director.isOwned    = true;
        director.guildleve.emplace();
        director.guildleve->guildleveId        = 120;
        director.guildleve->selectedDifficulty = 3;
        session.directors.push_back(std::move(director));
        session.nextDirectorId = 1;

        const bahamut::map::MapLuaStaticActorEntry aetheryteActor{
            bahamut::map::MakeNpcActorId(23001, actorNumber),
            "aetheryte",
            actorClassId,
            std::string(scriptPath),
            std::string(actorName)
        };
        bahamut::map::MapLuaRuntimeStatus menu = runtime.CallActorHook(
            session,
            23001,
            "sea0Field01",
            aetheryteActor,
            "onEventStarted");
        const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> choice = {
            LuaRuntimeNumber(6.0)
        };
        bahamut::map::MapLuaRuntimeStatus resolved =
            menu.Succeeded() && menu.eventCoroutineId != 0
                ? runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", menu.eventCoroutineId, choice)
                : menu;

        BAHAMUT_REQUIRE((menu.Succeeded() && menu.eventCoroutineId != 0), std::string(actorName) + " should wait on eventGLPlay");
        BAHAMUT_REQUIRE((resolved.Succeeded() && resolved.runtimeActions.size() == 4), std::string(actorName) + " choice 6 should resolve four actions");
        BAHAMUT_REQUIRE((resolved.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorAbandonGuildleve && resolved.runtimeActions[0].actorId == directorActorId), std::string(actorName) + " should fail the accepted attempt first");
        BAHAMUT_REQUIRE(resolved.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished, std::string(actorName) + " should finish the in-place area so its enemies despawn");
        BAHAMUT_REQUIRE((resolved.runtimeActions[2].kind == bahamut::map::MapLuaRuntimeActionKind::DirectorEnd && resolved.runtimeActions[2].actorId == directorActorId), std::string(actorName) + " should end the failed director separately");
        BAHAMUT_REQUIRE(resolved.runtimeActions[3].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, std::string(actorName) + " should retain normal event finalization");

        if (resolved.eventCoroutineId != 0)
        {
            static_cast<void>(host.ReleaseCoroutine(resolved.eventCoroutineId));
        }
        else if (menu.eventCoroutineId != 0 && !resolved.Succeeded())
        {
            static_cast<void>(host.ReleaseCoroutine(menu.eventCoroutineId));
        }
    };

    runChoiceSix(
        "chara/npc/object/aetheryte/AetheryteParent",
        "AetheryteParent",
        1280002,
        50);
    runChoiceSix(
        "chara/npc/object/aetheryte/AetheryteChild",
        "AetheryteChild",
        1280007,
        51);
}

TEST_CASE("Real aetherytes lower a running Guildleve difficulty", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    const auto runChoiceFour = [&](std::string_view             scriptPath,
                                   std::string_view             actorName,
                                   std::uint32_t                actorClassId,
                                   std::uint32_t                actorNumber,
                                   std::uint32_t                guildleveId,
                                   bool                         participant,
                                   std::array<double, 2>        reply,
                                   std::optional<std::uint32_t> expectedNative)
    {
        bahamut::map::MapSession session      = MakeSession();
        session.character->unlockedAetherytes = { actorClassId };

        const std::uint32_t directorActorId =
            bahamut::map::MakeDirectorActorId(23001, 0);
        bahamut::map::MapDirectorState director;
        director.directorId          = 0;
        director.actorId             = directorActorId;
        director.zoneId              = 23001;
        director.scriptPath          = "Guildleve/GuildleveCommon";
        director.isOwned             = true;
        director.isParticipantMirror = participant;
        director.guildleve.emplace();
        director.guildleve->guildleveId        = static_cast<std::uint16_t>(guildleveId);
        director.guildleve->selectedDifficulty = 3;
        session.directors.push_back(std::move(director));
        session.nextDirectorId = 1;

        const bahamut::map::MapLuaStaticActorEntry aetheryteActor{
            bahamut::map::MakeNpcActorId(23001, actorNumber),
            "aetheryte",
            actorClassId,
            std::string(scriptPath),
            std::string(actorName)
        };
        bahamut::map::MapLuaRuntimeStatus menu = runtime.CallActorHook(
            session,
            23001,
            "sea0Field01",
            aetheryteActor,
            "onEventStarted");
        const std::array<bahamut::map::MapLuaRuntimeActionArgument, 2> choice = {
            LuaRuntimeNumber(reply[0]), LuaRuntimeNumber(reply[1])
        };
        bahamut::map::MapLuaRuntimeStatus resolved =
            menu.Succeeded() && menu.eventCoroutineId != 0
                ? runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", menu.eventCoroutineId, choice)
                : menu;

        BAHAMUT_REQUIRE((menu.Succeeded() && menu.eventCoroutineId != 0), std::string(actorName) + " should wait on eventGLPlay");
        BAHAMUT_REQUIRE(resolved.Succeeded(), std::string(actorName) + " choice 4 should resolve");
        const auto lowered = std::find_if(resolved.runtimeActions.begin(), resolved.runtimeActions.end(), [](const auto& action)
                                          {
                                              return action.kind == bahamut::map::MapLuaRuntimeActionKind::DirectorLowerGuildleveDifficulty;
                                          });
        if (expectedNative)
        {
            BAHAMUT_REQUIRE((lowered != resolved.runtimeActions.end() && lowered->actorId == directorActorId && lowered->guildleveIndex == *expectedNative), std::string(actorName) + " should lower the owner's run to the chosen star level");
            BAHAMUT_REQUIRE(std::any_of(resolved.runtimeActions.begin(), resolved.runtimeActions.end(), [](const auto& action)
                                        {
                                            return action.kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage;
                                        }),
                            std::string(actorName) + " should report the lowered level");
        }
        else
        {
            BAHAMUT_REQUIRE(lowered == resolved.runtimeActions.end(), std::string(actorName) + " should ignore a refused choice 4");
        }

        if (resolved.eventCoroutineId != 0)
        {
            static_cast<void>(host.ReleaseCoroutine(resolved.eventCoroutineId));
        }
        else if (menu.eventCoroutineId != 0 && !resolved.Succeeded())
        {
            static_cast<void>(host.ReleaseCoroutine(menu.eventCoroutineId));
        }
    };

    // 12401 is a combat run at native difficulty 3, so 2 stars is native 1.
    runChoiceFour("chara/npc/object/aetheryte/AetheryteParent", "AetheryteParent", 1280002, 50, 12401, false, { 4.0, 2.0 }, 1U);
    runChoiceFour("chara/npc/object/aetheryte/AetheryteChild", "AetheryteChild", 1280007, 51, 12401, false, { 4.0, 3.0 }, 2U);
    // A higher or equal level, a participant and a fieldcraft run never lower.
    runChoiceFour("chara/npc/object/aetheryte/AetheryteParent", "AetheryteParent", 1280002, 50, 12401, false, { 4.0, 4.0 }, std::nullopt);
    runChoiceFour("chara/npc/object/aetheryte/AetheryteParent", "AetheryteParent", 1280002, 50, 12401, true, { 4.0, 2.0 }, std::nullopt);
    runChoiceFour("chara/npc/object/aetheryte/AetheryteParent", "AetheryteParent", 1280002, 50, 3200, false, { 4.0, 2.0 }, std::nullopt);
}

TEST_CASE("Disabled anima projects zero travel costs", "[map][map-lua-runtime-shop]")
{
    const bahamut::map::MapSettings priorSettings = bahamut::map::ActiveMapSettings();
    bahamut::map::MapSettings       settings      = priorSettings;
    settings.teleportAnimaRequired                = false;
    bahamut::map::SetActiveMapSettings(settings);

    bahamut::lua::LuaHost                      host(ProjectScriptsRoot());
    const bahamut::map::MapLuaStaticActorEntry childActor{
        bahamut::map::MakeNpcActorId(23001, 51),
        "aetheryte",
        1280007,
        "chara/npc/object/aetheryte/AetheryteChild",
        "AetheryteChild"
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        ProjectStaticActors(),
        { childActor });

    bahamut::map::MapSession directSession = MakeSession();
    directSession.character->anima         = 7U;
    // The direct teleport gate refuses an unattuned destination before the
    // confirmation, so the chosen Camp Bearded Rock node must be unlocked.
    directSession.character->unlockedAetherytes = { 1280002U };
    directSession.currentEventOwner             = bahamut::map::kStaticActorIdBase | 0x00005E9CU;
    directSession.currentEventType              = 0;
    directSession.currentEventName              = "commandForced";
    directSession.currentEventLuaParams         = LuaNumberTail({ 0 });

    bahamut::map::MapLuaRuntimeStatus regionStatus =
        runtime.CallEventStartedHook(directSession, 193, "ocn0Battle02");
    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> regionChoice = {
        LuaRuntimeNumber(1.0)
    };
    bahamut::map::MapLuaRuntimeStatus destinationStatus =
        runtime.ResumeEventCoroutine(directSession, 193, "ocn0Battle02", regionStatus.eventCoroutineId, regionChoice);
    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> destinationChoice = {
        LuaRuntimeNumber(2.0)
    };
    bahamut::map::MapLuaRuntimeStatus confirmStatus =
        runtime.ResumeEventCoroutine(directSession, 193, "ocn0Battle02", destinationStatus.eventCoroutineId, destinationChoice);

    const bahamut::map::MapLuaRuntimeAction* directMessage = nullptr;
    for (const bahamut::map::MapLuaRuntimeAction& action : confirmStatus.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::SendGameMessage)
        {
            directMessage = &action;
            break;
        }
    }

    bahamut::map::MapSession childSession         = MakeSession();
    childSession.character->anima                 = 7U;
    childSession.character->unlockedAetherytes    = { 1280002U, 1280007U };
    bahamut::map::MapLuaRuntimeStatus childStatus = runtime.CallActorHook(
        childSession,
        23001,
        "sea0Field01",
        childActor,
        "onEventStarted");
    const bahamut::map::MapLuaRuntimeAction* childMenu = nullptr;
    for (const bahamut::map::MapLuaRuntimeAction& action : childStatus.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction &&
            action.eventFunctionName == "eventAetheryteChildSelect")
        {
            childMenu = &action;
            break;
        }
    }

    BAHAMUT_REQUIRE((regionStatus.Succeeded() && destinationStatus.Succeeded() && confirmStatus.Succeeded()), "disabled-anima direct Teleport should reach its confirmation");
    BAHAMUT_REQUIRE((directMessage != nullptr && directMessage->luaParams.size() >= 2 && directMessage->luaParams[directMessage->luaParams.size() - 2].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && directMessage->luaParams[directMessage->luaParams.size() - 2].numberValue == 0.0 && directMessage->luaParams.back().type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && directMessage->luaParams.back().numberValue == 7.0), "disabled-anima direct Teleport should project a zero cost ahead of the current anima");
    BAHAMUT_REQUIRE((childStatus.Succeeded() && childMenu != nullptr && childMenu->luaParams.size() == 4 && childMenu->luaParams[3].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && childMenu->luaParams[3].numberValue == 0.0), "disabled-anima child gate menu should project a zero cost");

    if (confirmStatus.eventCoroutineId != 0)
    {
        static_cast<void>(host.ReleaseCoroutine(confirmStatus.eventCoroutineId));
    }
    if (childStatus.eventCoroutineId != 0)
    {
        static_cast<void>(host.ReleaseCoroutine(childStatus.eventCoroutineId));
    }
    bahamut::map::SetActiveMapSettings(priorSettings);
}

TEST_CASE("Real aetheryte unlock persists and reloads", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());

    const bahamut::map::MapLuaStaticActorEntry aetheryteActor{
        bahamut::map::MakeNpcActorId(23001, 50),
        "aetheryte",
        1280002,
        "chara/npc/object/aetheryte/AetheryteParent",
        "AetheryteParent"
    };
    bahamut::map::LuaHostMapRuntime runtime(host, {}, { aetheryteActor });

    bahamut::map::MapSession firstSession = MakeSession();
    BAHAMUT_REQUIRE(firstSession.character.has_value(), "fixture session should carry a character");
    firstSession.character->unlockedAetherytes.clear();
    firstSession.currentEventOwner = aetheryteActor.actorId;
    firstSession.currentEventType  = 0;
    firstSession.currentEventName  = "touch";

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*firstSession.character);

    bahamut::map::MapLuaRuntimeStatus firstStatus =
        runtime.CallEventStartedHook(firstSession, 23001, "sea0Field01");
    if (firstStatus.eventCoroutineId != 0)
    {
        static_cast<void>(host.ReleaseCoroutine(firstStatus.eventCoroutineId));
    }

    const bahamut::map::MapLuaRuntimeAction* firstToast = nullptr;
    for (const bahamut::map::MapLuaRuntimeAction& action : firstStatus.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::SendMessage)
        {
            firstToast = &action;
            break;
        }
    }

    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> firstUnlockCalls =
        characterInterface.db.callsMatching(bahamut::map::kSaveCharacterAetheryteSql);

    BAHAMUT_REQUIRE(firstStatus.Succeeded(), "first aetheryte touch should execute without error");
    BAHAMUT_REQUIRE((firstToast != nullptr && firstToast->message == "You are now attuned to the aetheryte."), "first touch should send the attunement toast");
    BAHAMUT_REQUIRE(std::find(firstSession.character->unlockedAetherytes.begin(), firstSession.character->unlockedAetherytes.end(), 1280002U) != firstSession.character->unlockedAetherytes.end(), "first touch should mutate the session's unlockedAetherytes set");
    BAHAMUT_REQUIRE(firstUnlockCalls.size() == 1, "first touch should persist exactly one chara_aetherytes row");
    BAHAMUT_REQUIRE((firstUnlockCalls.size() == 1 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(firstUnlockCalls[0], 0) == firstSession.character->id), "the persisted row should bind the touching character id");
    BAHAMUT_REQUIRE((firstUnlockCalls.size() == 1 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(firstUnlockCalls[0], 1) == 1280002U), "the persisted row should bind the touched aetheryte id");

    bahamut::map::CharacterLoadResult reloaded =
        bahamut::map::LoadCharacterCore(firstSession.character->id);
    BAHAMUT_REQUIRE((reloaded.Succeeded() && reloaded.character.has_value()), "reload after unlock should succeed");
    BAHAMUT_REQUIRE((reloaded.character.has_value() && std::find(reloaded.character->unlockedAetherytes.begin(), reloaded.character->unlockedAetherytes.end(), 1280002U) != reloaded.character->unlockedAetherytes.end()), "a fresh load should see the persisted attunement (HasAetheryteNodeUnlocked would read true)");
    REQUIRE(reloaded.character.has_value());

    bahamut::map::MapSession secondSession = MakeSession();
    secondSession.character                = *reloaded.character;
    secondSession.currentEventOwner        = aetheryteActor.actorId;
    secondSession.currentEventType         = 0;
    secondSession.currentEventName         = "touch";

    bahamut::map::MapLuaRuntimeStatus secondStatus =
        runtime.CallEventStartedHook(secondSession, 23001, "sea0Field01");
    if (secondStatus.eventCoroutineId != 0)
    {
        static_cast<void>(host.ReleaseCoroutine(secondStatus.eventCoroutineId));
    }

    const bahamut::map::MapLuaRuntimeAction* secondToast = nullptr;
    for (const bahamut::map::MapLuaRuntimeAction& action : secondStatus.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::SendMessage)
        {
            secondToast = &action;
            break;
        }
    }

    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> secondUnlockCalls =
        characterInterface.db.callsMatching(bahamut::map::kSaveCharacterAetheryteSql);

    BAHAMUT_REQUIRE(secondStatus.Succeeded(), "second aetheryte touch should execute without error");
    BAHAMUT_REQUIRE(secondToast == nullptr, "an already-attuned re-touch should not re-fire the toast");
    BAHAMUT_REQUIRE(secondUnlockCalls.size() == 1, "an already-attuned re-touch should not persist a duplicate row");
}

TEST_CASE("Real camp gatewarden registration queues the favored slot before the fee", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());

    const bahamut::map::MapLuaStaticActorEntry gatewarden{
        bahamut::map::MakeNpcActorId(23001, 51),
        "gatewarden",
        1500007,
        "chara/npc/populace/PopulaceCampMaster",
        "PopulaceCampMaster"
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        ProjectStaticActors(),
        { gatewarden });

    bahamut::map::MapSession session = MakeShopSalesmanSession(500, false);
    session.currentEventOwner        = gatewarden.actorId;
    session.currentEventType         = 0;
    session.currentEventName         = "talkDefault";
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);

    bahamut::map::MapLuaRuntimeStatus talkStatus =
        runtime.CallEventStartedHook(session, 23001, "sea0Field01");
    BAHAMUT_REQUIRE((talkStatus.Succeeded() && talkStatus.eventCoroutineId != 0), "the gatewarden talk should pause on defTalk");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> firstSlot = {
        LuaRuntimeNumber(1.0)
    };
    const bahamut::map::MapLuaRuntimeStatus status =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", talkStatus.eventCoroutineId, firstSlot);
    BAHAMUT_REQUIRE(status.Succeeded(), "the registration should run without error");

    const auto stored  = std::find_if(status.runtimeActions.begin(), status.runtimeActions.end(), [](const auto& action)
                                      {
                                         return action.kind == bahamut::map::MapLuaRuntimeActionKind::PlayerSetVar;
                                      });
    const auto charged = std::find_if(status.runtimeActions.begin(), status.runtimeActions.end(), [](const auto& action)
                                      {
                                          return action.kind == bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItem;
                                      });
    REQUIRE(stored != status.runtimeActions.end());
    REQUIRE(charged != status.runtimeActions.end());
    CHECK(stored < charged);
    CHECK(stored->varName == "favoredAetheryte1");
    CHECK(stored->varValue == 1280002);
    CHECK(charged->itemId == 1000001);
    CHECK(charged->quantity == 500);
}

TEST_CASE("Real Set Homepoint choice persists and reloads and resolves the return", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());

    const bahamut::map::MapLuaStaticActorEntry aetheryteActor{
        bahamut::map::MakeNpcActorId(23001, 50),
        "aetheryte",
        1280002,
        "chara/npc/object/aetheryte/AetheryteParent",
        "AetheryteParent"
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        ProjectStaticActors(),
        { aetheryteActor });

    bahamut::map::MapSession firstSession = MakeSession();
    BAHAMUT_REQUIRE(firstSession.character.has_value(), "sethomepoint setup should carry a character");
    firstSession.character->unlockedAetherytes = { 1280002U };
    firstSession.character->homepoint          = 0;
    firstSession.currentEventOwner             = aetheryteActor.actorId;
    firstSession.currentEventType              = 0;
    firstSession.currentEventName              = "touch";

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*firstSession.character);

    bahamut::map::MapLuaRuntimeStatus menuStatus =
        runtime.CallEventStartedHook(firstSession, 23001, "sea0Field01");
    BAHAMUT_REQUIRE((menuStatus.Succeeded() && menuStatus.eventCoroutineId != 0), "aetheryte menu open should pause on eventAetheryteParentSelect");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> setHomePointChoice = {
        LuaRuntimeNumber(-2.0)
    };
    bahamut::map::MapLuaRuntimeStatus setStatus =
        runtime.ResumeEventCoroutine(firstSession, 23001, "sea0Field01", menuStatus.eventCoroutineId, setHomePointChoice);
    BAHAMUT_REQUIRE(setStatus.Succeeded(), "resuming with the Set Homepoint choice should execute without error");

    if (setStatus.eventCoroutineId != 0)
    {
        const std::vector<bahamut::map::MapLuaRuntimeActionArgument> noArguments;
        bahamut::map::MapLuaRuntimeStatus                            finishStatus =
            runtime.ResumeEventCoroutine(firstSession, 23001, "sea0Field01", setStatus.eventCoroutineId, noArguments);
        BAHAMUT_REQUIRE(finishStatus.Succeeded(), "finishing the Set Homepoint coroutine should not error");
    }

    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> homePointCalls =
        characterInterface.db.callsMatching(bahamut::map::kSaveHomePointSql);

    BAHAMUT_REQUIRE((firstSession.character.has_value() && firstSession.character->homepoint == 1280002U), "Set Homepoint should mutate the session's homepoint");
    BAHAMUT_REQUIRE(homePointCalls.size() == 1, "Set Homepoint should persist exactly one chara.homepoint update");
    BAHAMUT_REQUIRE((homePointCalls.size() == 1 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(homePointCalls[0], 0) == 1280002U), "the persisted update should bind the touched aetheryte id");
    BAHAMUT_REQUIRE((homePointCalls.size() == 1 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(homePointCalls[0], 1) == firstSession.character->id), "the persisted update should bind the setting character id");

    bahamut::map::CharacterLoadResult reloaded =
        bahamut::map::LoadCharacterCore(firstSession.character->id);
    BAHAMUT_REQUIRE((reloaded.Succeeded() && reloaded.character.has_value()), "reload after Set Homepoint should succeed");
    BAHAMUT_REQUIRE((reloaded.character.has_value() && reloaded.character->homepoint == 1280002U), "a fresh load should see the persisted homepoint");
    REQUIRE(reloaded.character.has_value());

    bahamut::map::MapSession returnSession = MakeSession();
    returnSession.character                = *reloaded.character;
    returnSession.character->parameters.hp = 1;
    returnSession.currentEventOwner        = bahamut::map::kStaticActorIdBase | 0x00005E9CU;
    returnSession.currentEventType         = 0;
    returnSession.currentEventName         = "commandForced";
    returnSession.currentEventLuaParams    = LuaNumberTail({ 1 }); // isTeleport = true -> Return branch

    bahamut::map::MapLuaRuntimeStatus returnStatus =
        runtime.CallEventStartedHook(returnSession, 193, "ocn0Battle02");
    BAHAMUT_REQUIRE((returnStatus.Succeeded() && returnStatus.eventCoroutineId != 0), "real TeleportCommand Return branch should pause on delegateCommand");
    BAHAMUT_REQUIRE((returnStatus.runtimeActions.size() > 1 && returnStatus.runtimeActions[1].luaParams.size() == 7 && returnStatus.runtimeActions[1].luaParams[5].type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && returnStatus.runtimeActions[1].luaParams[5].numberValue == 1280002.0), "delegateCommand's eventConfirm should carry the reloaded GetHomePoint() value");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> confirmReturn = {
        LuaRuntimeNumber(1.0)
    };
    bahamut::map::MapLuaRuntimeStatus resolveStatus =
        runtime.ResumeEventCoroutine(returnSession, 193, "ocn0Battle02", returnStatus.eventCoroutineId, confirmReturn);

    const bahamut::map::MapLuaRuntimeAction* aetheryteWarp = nullptr;
    for (const bahamut::map::MapLuaRuntimeAction& action : resolveStatus.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::WorldManagerWarpToAetheryte)
        {
            aetheryteWarp = &action;
            break;
        }
    }

    BAHAMUT_REQUIRE(resolveStatus.Succeeded(), "resolving TeleportCommand Return should execute without error");
    BAHAMUT_REQUIRE(aetheryteWarp != nullptr, "TeleportCommand Return should resolve a server-owned aetheryte warp");
    BAHAMUT_REQUIRE((aetheryteWarp != nullptr && aetheryteWarp->aetheryteId == 1280002U), "the resolved teleport operation should preserve the destination aetheryte id");
}

// Mytesyn gates his inn desk on this side quest, so the inn cases seed it as
// completed and the negative case leaves it out (scripts/quests/side/The_Ink_Thief.lua).
static constexpr std::uint32_t kInkThiefQuestId = 110838;

static bahamut::map::MapLuaStaticActorEntry MakeMytesynActor()
{
    return bahamut::map::MapLuaStaticActorEntry{
        bahamut::map::MakeNpcActorId(181, 1),
        "Mytesyn",
        1000167,
        "/Chara/Npc/Populace/PopulaceStandard",
        "PopulaceStandard"
    };
}

// True when the status paused on a delegateEvent carrying this delegate name.
static bool DelegatesEventNamed(
    const bahamut::map::MapLuaRuntimeStatus& status,
    std::string_view                         delegateName)
{
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        if (action.kind != bahamut::map::MapLuaRuntimeActionKind::RunEventFunction ||
            action.eventFunctionName != "delegateEvent")
        {
            continue;
        }
        for (const bahamut::map::MapLuaRuntimeActionArgument& param : action.luaParams)
        {
            if (param.type == bahamut::map::MapLuaRuntimeActionArgumentType::String &&
                param.stringValue == delegateName)
            {
                return true;
            }
        }
    }
    return false;
}

TEST_CASE("Real inn homepoint persists and reloads", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());

    const bahamut::map::MapLuaStaticActorEntry mytesynActor = MakeMytesynActor();
    bahamut::map::LuaHostMapRuntime            runtime(host, {}, { mytesynActor });
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::map::MapSession session = MakeSession();
    BAHAMUT_REQUIRE(session.character.has_value(), "inn homepoint setup should carry a character");
    session.character->homepointInn = 0;
    session.character->completedQuests.push_back(kInkThiefQuestId);
    session.currentEventOwner = mytesynActor.actorId;
    session.currentEventType  = 0;
    session.currentEventName  = "talk";

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);

    bahamut::map::MapLuaRuntimeStatus menuStatus =
        runtime.CallActorHook(
            session,
            181,
            "sea0Town01",
            mytesynActor,
            "onEventStarted");
    BAHAMUT_REQUIRE((menuStatus.Succeeded() && menuStatus.eventCoroutineId != 0), "Mytesyn inn menu should pause on delegateEvent");
    BAHAMUT_REQUIRE(DelegatesEventNamed(menuStatus, "defaultTalkWithInn_Desk"), "a completed Ink Thief should open the Mytesyn inn desk menu");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> setInnChoice = {
        LuaRuntimeNumber(2.0)
    };
    bahamut::map::MapLuaRuntimeStatus setStatus =
        runtime.ResumeEventCoroutine(session, 181, "sea0Town01", menuStatus.eventCoroutineId, setInnChoice);
    BAHAMUT_REQUIRE(setStatus.Succeeded(), "Mytesyn inn homepoint choice should execute");

    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> saveCalls =
        characterInterface.db.callsMatching(bahamut::map::kSaveHomePointInnSql);

    BAHAMUT_REQUIRE(session.character->homepointInn == 1U, "Mytesyn should set the Limsa secondary homepoint");
    BAHAMUT_REQUIRE(saveCalls.size() == 1, "Mytesyn should persist exactly one chara.homepoint_inn update");
    BAHAMUT_REQUIRE((saveCalls.size() == 1 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint8_t>(saveCalls[0], 0) == 1U), "the inn homepoint update should bind the Limsa inn id");
    BAHAMUT_REQUIRE((saveCalls.size() == 1 && bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(saveCalls[0], 1) == session.character->id), "the inn homepoint update should bind the setting character id");

    bahamut::map::CharacterLoadResult reloaded =
        bahamut::map::LoadCharacterCore(session.character->id);
    BAHAMUT_REQUIRE((reloaded.Succeeded() && reloaded.character.has_value()), "reload after setting the inn homepoint should succeed");
    BAHAMUT_REQUIRE((reloaded.character.has_value() && reloaded.character->homepointInn == 1U), "a fresh load should see the persisted inn homepoint");
}

TEST_CASE("Real Mytesyn inn desk is gated on a completed Ink Thief", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());

    const bahamut::map::MapLuaStaticActorEntry mytesynActor = MakeMytesynActor();
    bahamut::map::LuaHostMapRuntime            runtime(host, {}, { mytesynActor });
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::map::MapSession session = MakeSession();
    BAHAMUT_REQUIRE(session.character.has_value(), "gated inn desk setup should carry a character");
    session.character->homepointInn = 0;
    session.character->completedQuests.clear();
    session.currentEventOwner = mytesynActor.actorId;
    session.currentEventType  = 0;
    session.currentEventName  = "talk";

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);

    bahamut::map::MapLuaRuntimeStatus talkStatus =
        runtime.CallActorHook(
            session,
            181,
            "sea0Town01",
            mytesynActor,
            "onEventStarted");
    BAHAMUT_REQUIRE((talkStatus.Succeeded() && talkStatus.eventCoroutineId != 0), "the gated Mytesyn talk should pause on delegateEvent");

    BAHAMUT_REQUIRE(DelegatesEventNamed(talkStatus, "defaultTalkWithMytesyn_001"), "an incomplete Ink Thief should delegate the normal Mytesyn line");
    BAHAMUT_REQUIRE(!DelegatesEventNamed(talkStatus, "defaultTalkWithInn_Desk"), "an incomplete Ink Thief should not open the inn desk menu");

    // Answering the normal line the way the inn menu is answered must still
    // leave the homepoint untouched.
    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> setInnChoice = {
        LuaRuntimeNumber(2.0)
    };
    bahamut::map::MapLuaRuntimeStatus resumed =
        runtime.ResumeEventCoroutine(session, 181, "sea0Town01", talkStatus.eventCoroutineId, setInnChoice);

    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> saveCalls =
        characterInterface.db.callsMatching(bahamut::map::kSaveHomePointInnSql);

    BAHAMUT_REQUIRE(resumed.Succeeded(), "the gated Mytesyn talk should finish without error");
    BAHAMUT_REQUIRE(session.character->homepointInn == 0U, "the gated Mytesyn talk should leave the secondary homepoint unset");
    BAHAMUT_REQUIRE(saveCalls.empty(), "the gated Mytesyn talk should write no chara.homepoint_inn update");
}

TEST_CASE("Lua host runtime captures the RetainerFurniture bell boundary", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost                      host(RetainerBellScriptsRoot());
    const std::uint32_t                        bellActorId = bahamut::map::MakeNpcActorId(23001, 1);
    const bahamut::map::MapLuaStaticActorEntry bellActor =
        MakeRetainerBellActor(bellActorId);
    bahamut::map::LuaHostMapRuntime runtime(host, {}, { bellActor });

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus start =
        runtime.CallActorHook(
            session,
            23001,
            "sea0Field01",
            bellActor,
            "onEventStarted");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> selectRetainer = {
        LuaRuntimeNumber(1.0)
    };
    bahamut::map::MapLuaRuntimeStatus ringBell =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", start.eventCoroutineId, selectRetainer);

    const std::vector<bahamut::map::MapLuaRuntimeActionArgument> noArguments;
    bahamut::map::MapLuaRuntimeStatus                            retainerMenu =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", ringBell.eventCoroutineId, noArguments);

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> closeMenu = {
        LuaRuntimeNumber(0.0)
    };
    bahamut::map::MapLuaRuntimeStatus finish =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", retainerMenu.eventCoroutineId, closeMenu);

    BAHAMUT_REQUIRE(start.Succeeded(), "LuaHost RetainerFurniture should start the bell script");
    BAHAMUT_REQUIRE(start.scriptPath == "actor_templates/object/RetainerFurniture", "LuaHost RetainerFurniture should use the base path");
    BAHAMUT_REQUIRE(start.runtimeActions.size() == 1, "LuaHost RetainerFurniture should first call the retainer picker");
    BAHAMUT_REQUIRE(start.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction, "LuaHost RetainerFurniture should capture the retainer picker client call");
    BAHAMUT_REQUIRE(start.runtimeActions[0].eventFunctionName == "eventPushStepOpenRetainerMenu", "LuaHost RetainerFurniture should preserve the retainer picker function");
    BAHAMUT_REQUIRE(start.eventCoroutineId != 0, "LuaHost RetainerFurniture should wait for retainer picker response");
    BAHAMUT_REQUIRE(ringBell.Succeeded(), "LuaHost RetainerFurniture should resume into the ring bell call");
    BAHAMUT_REQUIRE(ringBell.runtimeActions.size() == 1, "LuaHost RetainerFurniture should capture eventRingBell");
    BAHAMUT_REQUIRE(ringBell.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction, "LuaHost RetainerFurniture ring step should be a client function");
    BAHAMUT_REQUIRE(ringBell.runtimeActions[0].eventFunctionName == "eventRingBell", "LuaHost RetainerFurniture should preserve eventRingBell");
    BAHAMUT_REQUIRE(ringBell.eventCoroutineId != 0, "LuaHost RetainerFurniture should wait after ringing the bell");
    BAHAMUT_REQUIRE(retainerMenu.Succeeded(), "LuaHost RetainerFurniture should resume into SpawnRetainer");
    BAHAMUT_REQUIRE(retainerMenu.runtimeActions.size() == 2, "LuaHost RetainerFurniture should capture spawn and retainer menu");
    BAHAMUT_REQUIRE(retainerMenu.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::SpawnRetainer, "LuaHost RetainerFurniture should capture SpawnRetainer");
    BAHAMUT_REQUIRE(retainerMenu.runtimeActions[0].actorId == bellActorId, "LuaHost RetainerFurniture should capture the bell actor id");
    BAHAMUT_REQUIRE(retainerMenu.runtimeActions[0].retainerIndex == 1, "LuaHost RetainerFurniture should capture the selected retainer index");
    BAHAMUT_REQUIRE(retainerMenu.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction, "LuaHost RetainerFurniture should enter the retainer menu");
    BAHAMUT_REQUIRE(retainerMenu.runtimeActions[1].eventFunctionName == "eventTalkRetainerMenu", "LuaHost RetainerFurniture should preserve the retainer menu function");
    BAHAMUT_REQUIRE(retainerMenu.eventCoroutineId != 0, "LuaHost RetainerFurniture should wait for retainer menu response");
    BAHAMUT_REQUIRE(finish.Succeeded(), "LuaHost RetainerFurniture should resume out of the retainer menu");
    BAHAMUT_REQUIRE(finish.runtimeActions.size() == 2, "LuaHost RetainerFurniture no-market branch should despawn and end");
    BAHAMUT_REQUIRE(finish.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::DespawnRetainer, "LuaHost RetainerFurniture should capture DespawnRetainer");
    BAHAMUT_REQUIRE(finish.runtimeActions[1].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost RetainerFurniture should end the bell event");
    BAHAMUT_REQUIRE(finish.eventCoroutineId == 0, "LuaHost RetainerFurniture should finish after the no-market branch");

    if (start.eventCoroutineId != 0 && !finish.Succeeded())
    {
        static_cast<void>(host.ReleaseCoroutine(start.eventCoroutineId));
    }
}

TEST_CASE("Lua host runtime calls the OrdinaryRetainer no-market branch", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost                      host(RetainerBellScriptsRoot());
    const std::uint32_t                        retainerActorId = bahamut::map::MakeNpcActorId(23001, 0);
    const bahamut::map::MapLuaStaticActorEntry retainerActor =
        MakeOrdinaryRetainerActor(retainerActorId);
    bahamut::map::LuaHostMapRuntime runtime(host, {}, { retainerActor });

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus start =
        runtime.CallActorHook(
            session,
            23001,
            "sea0Field01",
            retainerActor,
            "onEventStarted");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> closeMenu = {
        LuaRuntimeNumber(0.0)
    };
    bahamut::map::MapLuaRuntimeStatus finish =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", start.eventCoroutineId, closeMenu);

    BAHAMUT_REQUIRE(start.Succeeded(), "LuaHost OrdinaryRetainer should start the retainer event");
    BAHAMUT_REQUIRE(start.scriptPath == "actor_templates/retainer/OrdinaryRetainer", "LuaHost OrdinaryRetainer should use the base path");
    BAHAMUT_REQUIRE(start.runtimeActions.size() == 1, "LuaHost OrdinaryRetainer should first call the retainer menu");
    BAHAMUT_REQUIRE(start.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction, "LuaHost OrdinaryRetainer should capture the menu client call");
    BAHAMUT_REQUIRE(start.runtimeActions[0].eventFunctionName == "eventTalkRetainerMenu", "LuaHost OrdinaryRetainer should preserve the menu function");
    BAHAMUT_REQUIRE(finish.Succeeded(), "LuaHost OrdinaryRetainer should finish no-market branch");
    BAHAMUT_REQUIRE(finish.runtimeActions.size() == 1, "LuaHost OrdinaryRetainer no-market branch should only end the event");
    BAHAMUT_REQUIRE(finish.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost OrdinaryRetainer no-market branch should capture EndEvent");
    BAHAMUT_REQUIRE(finish.eventCoroutineId == 0, "LuaHost OrdinaryRetainer no-market branch should not wait again");

    if (start.eventCoroutineId != 0 && !finish.Succeeded())
    {
        static_cast<void>(host.ReleaseCoroutine(start.eventCoroutineId));
    }
}

TEST_CASE("Lua host runtime calls the OrdinaryRetainer bazaar branch", "[map][map-lua-runtime-shop]")
{
    bahamut::lua::LuaHost                      host(RetainerBellScriptsRoot());
    const std::uint32_t                        retainerActorId = bahamut::map::MakeNpcActorId(23001, 0);
    const bahamut::map::MapLuaStaticActorEntry retainerActor =
        MakeOrdinaryRetainerActor(retainerActorId);
    bahamut::map::LuaHostMapRuntime runtime(host, {}, { retainerActor });

    bahamut::map::MapSession session = MakeSession();

    bahamut::map::MapLuaRuntimeStatus start =
        runtime.CallActorHook(
            session,
            23001,
            "sea0Field01",
            retainerActor,
            "onEventStarted");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> selectBazaar = {
        LuaRuntimeNumber(2.0)
    };
    bahamut::map::MapLuaRuntimeStatus openList =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", start.eventCoroutineId, selectBazaar);

    const std::vector<bahamut::map::MapLuaRuntimeActionArgument> noArguments;
    bahamut::map::MapLuaRuntimeStatus                            selectList =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", openList.eventCoroutineId, noArguments);

    bahamut::map::MapLuaRuntimeStatus closeList =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", selectList.eventCoroutineId, noArguments);

    bahamut::map::MapLuaRuntimeStatus menuAgain =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", closeList.eventCoroutineId, noArguments);

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> closeMenu = {
        LuaRuntimeNumber(0.0)
    };
    bahamut::map::MapLuaRuntimeStatus finish =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", menuAgain.eventCoroutineId, closeMenu);

    BAHAMUT_REQUIRE(start.Succeeded(), "LuaHost OrdinaryRetainer bazaar should start the retainer event");
    BAHAMUT_REQUIRE(start.runtimeActions.size() == 1, "LuaHost OrdinaryRetainer bazaar should first call the retainer menu");
    BAHAMUT_REQUIRE(start.runtimeActions[0].eventFunctionName == "eventTalkRetainerMenu", "LuaHost OrdinaryRetainer bazaar should preserve retainer menu function");
    BAHAMUT_REQUIRE(openList.Succeeded(), "LuaHost OrdinaryRetainer bazaar should resume into item list open");
    BAHAMUT_REQUIRE(openList.runtimeActions.size() == 1, "LuaHost OrdinaryRetainer bazaar should capture item list open");
    BAHAMUT_REQUIRE(openList.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction, "LuaHost OrdinaryRetainer bazaar open should be a client function");
    BAHAMUT_REQUIRE(openList.runtimeActions[0].eventFunctionName == "eventTalkRetainerItemList", "LuaHost OrdinaryRetainer bazaar should preserve item list function");
    BAHAMUT_REQUIRE((openList.runtimeActions[0].luaParams.size() == 1 && openList.runtimeActions[0].luaParams[0].numberValue == 1.0), "LuaHost OrdinaryRetainer bazaar should open the item list");
    BAHAMUT_REQUIRE(selectList.Succeeded(), "LuaHost OrdinaryRetainer bazaar should resume into item list select");
    BAHAMUT_REQUIRE(selectList.runtimeActions.size() == 1, "LuaHost OrdinaryRetainer bazaar should capture item list select");
    BAHAMUT_REQUIRE(selectList.runtimeActions[0].eventFunctionName == "eventTalkRetainerItemList", "LuaHost OrdinaryRetainer bazaar select should preserve item list function");
    BAHAMUT_REQUIRE((selectList.runtimeActions[0].luaParams.size() == 1 && selectList.runtimeActions[0].luaParams[0].numberValue == 2.0), "LuaHost OrdinaryRetainer bazaar should select item list mode");
    BAHAMUT_REQUIRE(closeList.Succeeded(), "LuaHost OrdinaryRetainer bazaar should resume into item list close");
    BAHAMUT_REQUIRE(closeList.runtimeActions.size() == 1, "LuaHost OrdinaryRetainer bazaar should capture item list close");
    BAHAMUT_REQUIRE(closeList.runtimeActions[0].eventFunctionName == "eventTalkRetainerItemList", "LuaHost OrdinaryRetainer bazaar close should preserve item list function");
    BAHAMUT_REQUIRE((closeList.runtimeActions[0].luaParams.size() == 1 && closeList.runtimeActions[0].luaParams[0].numberValue == 3.0), "LuaHost OrdinaryRetainer bazaar should close item list mode");
    BAHAMUT_REQUIRE(menuAgain.Succeeded(), "LuaHost OrdinaryRetainer bazaar should return to retainer menu");
    BAHAMUT_REQUIRE(menuAgain.runtimeActions.size() == 1, "LuaHost OrdinaryRetainer bazaar should capture returned retainer menu");
    BAHAMUT_REQUIRE(menuAgain.runtimeActions[0].eventFunctionName == "eventTalkRetainerMenu", "LuaHost OrdinaryRetainer bazaar should preserve returned menu function");
    BAHAMUT_REQUIRE(finish.Succeeded(), "LuaHost OrdinaryRetainer bazaar should finish after close menu");
    BAHAMUT_REQUIRE(finish.runtimeActions.size() == 1, "LuaHost OrdinaryRetainer bazaar close-menu branch should end event");
    BAHAMUT_REQUIRE(finish.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent, "LuaHost OrdinaryRetainer bazaar close-menu branch should capture EndEvent");
    BAHAMUT_REQUIRE(finish.eventCoroutineId == 0, "LuaHost OrdinaryRetainer bazaar should finish after close menu");

    if (start.eventCoroutineId != 0 && !finish.Succeeded())
    {
        static_cast<void>(host.ReleaseCoroutine(start.eventCoroutineId));
    }
}

TEST_CASE("NPC repair refusal is spoken by the repairer before the talk ends", "[map][lua][npc][map-lua-runtime-shop]")
{
    using namespace bahamut::map;
    const MapLuaStaticActorEntry actor{ MakeNpcActorId(23001, 19), "repairer", 1000458, "chara/npc/populace/PopulaceItemRepairer", "PopulaceItemRepairer" };
    MapLuaItemEntry              catalog;
    catalog.itemId     = 8011608;
    catalog.name       = "Unrepairable Item";
    catalog.category   = "Normal/StandardItem";
    catalog.maxStack   = 1;
    catalog.durability = 1000;
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    LuaHostMapRuntime     runtime(host, {}, { actor }, { catalog });
    auto                  session = MakeSession();
    session.character->itemPackages.clear();
    CharacterItemPackage normal;
    normal.packageId = kCharacterItemPackageNormal;
    auto item        = MakeInventoryItem(0x700000, 8011608, 1);
    item.modifiers   = CharacterItemModifiers{ .durability = 500 };
    normal.items.push_back(item);
    session.character->itemPackages.push_back(normal);
    session.character->activeEquipment.entries = { { 8, item.serverItemId, item.itemId, std::size_t{ 0 } } };

    auto welcome = runtime.CallActorHook(session, 23001, "sea0Field01", actor, "onEventStarted");
    REQUIRE(welcome.Succeeded());
    const std::array choose    = { LuaRuntimeNumber(1) };
    auto             selection = runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", welcome.eventCoroutineId, choose);
    REQUIRE(selection.Succeeded());
    // A row, and whether the player picked a single slot or repair-all.
    for (const int row : { 3, -1 })
    {
        INFO(row);
        if (row == -1)
        {
            welcome = runtime.CallActorHook(session, 23001, "sea0Field01", actor, "onEventStarted");
            REQUIRE(welcome.Succeeded());
            selection = runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", welcome.eventCoroutineId, choose);
            REQUIRE(selection.Succeeded());
        }

        const std::array picked  = { LuaRuntimeNumber(row), LuaRuntimeNumber(1) };
        auto             refusal = runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", selection.eventCoroutineId, picked);
        REQUIRE(refusal.Succeeded());
        REQUIRE(refusal.runtimeActions.size() == 1);
        const auto& say = refusal.runtimeActions.front();
        CHECK(say.kind == MapLuaRuntimeActionKind::RunEventFunction);
        CHECK(say.eventFunctionName == "say");
        REQUIRE(say.luaParams.size() == 3);
        CHECK(say.luaParams[0].type == MapLuaRuntimeActionArgumentType::ActorId);
        CHECK(say.luaParams[0].actorId == kWorldMasterActorId);
        CHECK(say.luaParams[1].numberValue == 40213.0);
        CHECK(say.luaParams[2].numberValue == 0.0);

        auto finish = runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", refusal.eventCoroutineId, {});
        REQUIRE(finish.Succeeded());
        REQUIRE_FALSE(finish.runtimeActions.empty());
        CHECK(finish.runtimeActions.front().eventFunctionName == "finishTalkTurn");
        runtime.ReleaseCoroutine(finish.eventCoroutineId);
    }
}

TEST_CASE("NPC repair recorded decoder keeps exact instances and rejects ambiguous IDs", "[map][lua][npc][map-lua-runtime-shop]")
{
    using namespace bahamut::map;
    const MapLuaStaticActorEntry actor{ MakeNpcActorId(23001, 19), "repairer", 1000458, "chara/npc/populace/PopulaceItemRepairer", "PopulaceItemRepairer" };
    MapLuaItemEntry              catalog;
    catalog.itemId         = 8011608;
    catalog.name           = "Selected Repair Item";
    catalog.category       = "Normal/StandardItem";
    catalog.maxStack       = 1;
    catalog.durability     = 1000;
    catalog.equipmentLevel = 30;
    catalog.isRepairable   = true;
    // This is an adapter control, with handmade actor/catalog/session. The
    // npc_interaction_tests.cpp owns SQL and normal Garthrite streaming proof.
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    LuaHostMapRuntime     runtime(host, {}, { actor }, { catalog });
    const sol::function   repairHook = host.ResolveFunctionFromActorTemplate(
        "actor_templates/populace/PopulaceItemRepairer", "onEventStarted");
    REQUIRE(repairHook.valid());
    sol::state_view lua(host.RawState());
    lua.open_libraries(sol::lib::debug);
    lua["repairHook"] = repairHook;
    REQUIRE(lua.safe_script(R"lua(
        repairDecoderCalls = 0
        for i = 1, 30 do
            local name, value = debug.getupvalue(repairHook, i)
            if name == 'entity' then
                local original = value.completeNpcRepair
                value.completeNpcRepair = function(player, quote)
                    repairDecoderCalls = repairDecoderCalls + 1
                    if repairOldArity then
                        player:getItemPackage(bahamut.inventoryLocation.NORMAL):repairItemAtSlotForGil(quote.slot)
                        return true
                    end
                    quote.serverItemId = repairInstance
                    if repairNonfinite then quote.durability = math.huge end
                    if repairQuality then quote.quality = 256 end
                    if repairFraction then quote.quantity = 1.5 end
                    if repairOverflow then quote.slot = 65536 end
                    return original(player, quote)
                end
                repairWrapped = true
                break
            end
        end
    )lua",
                            sol::script_pass_on_error)
                .valid());
    REQUIRE(lua["repairWrapped"].get<bool>());
    auto session = MakeSession();
    session.character->itemPackages.clear();
    CharacterItemPackage normal;
    normal.packageId = kCharacterItemPackageNormal;
    auto item        = MakeInventoryItem(8070451008989298689ULL, 8011608, 1);
    item.modifiers   = CharacterItemModifiers{ .durability = 500 };
    normal.items.push_back(item);
    session.character->itemPackages.push_back(normal);
    CharacterItemPackage currency;
    currency.packageId = kCharacterItemPackageCurrencyCrystals;
    currency.items.push_back(MakeInventoryItem(0x600000, 1000001, 500));
    session.character->itemPackages.push_back(currency);
    session.character->activeEquipment.entries = { { 8, item.serverItemId, item.itemId, std::size_t{ 0 } } };
    std::uint32_t decoderCalls                 = 0;
    const auto    dispatch                     = [&]()
    {
        auto welcome = runtime.CallActorHook(session, 23001, "sea0Field01", actor, "onEventStarted");
        REQUIRE(welcome.Succeeded());
        const std::array choose    = { LuaRuntimeNumber(1) };
        auto             selection = runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", welcome.eventCoroutineId, choose);
        REQUIRE(selection.Succeeded());
        const std::array row          = { LuaRuntimeNumber(3), LuaRuntimeNumber(1) };
        auto             confirmation = runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", selection.eventCoroutineId, row);
        REQUIRE(confirmation.Succeeded());
        std::array<MapLuaRuntimeActionArgument, 1> accept{};
        accept[0].type      = MapLuaRuntimeActionArgumentType::Boolean;
        accept[0].boolValue = true;
        auto accepted       = runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", confirmation.eventCoroutineId, accept);
        REQUIRE(accepted.Succeeded());
        REQUIRE(lua["repairDecoderCalls"].get<std::uint32_t>() == ++decoderCalls);
        const auto repair = std::find_if(accepted.runtimeActions.begin(), accepted.runtimeActions.end(), [](const auto& action)
                                         {
                                             return action.kind == MapLuaRuntimeActionKind::ItemPackageRepairItemNpc;
                                         });
        REQUIRE(repair != accepted.runtimeActions.end());
        REQUIRE(std::none_of(accepted.runtimeActions.begin(), accepted.runtimeActions.end(), [](const auto& action)
                             {
                                 return action.kind == MapLuaRuntimeActionKind::ItemPackageRemoveItem;
                             }));
        const auto quote = repair->npcRepairQuotes.empty() ? std::nullopt : std::optional{ repair->npcRepairQuotes.front() };
        runtime.ReleaseCoroutine(accepted.eventCoroutineId);
        return quote;
    };
    lua["repairInstance"] = "8070451008989298689";
    auto exact            = dispatch();
    REQUIRE(exact);
    CHECK(exact->serverItemId == 8070451008989298689ULL);
    CHECK(exact->expectedDurability == 500);
    CHECK(exact->targetDurability == 1000);
    CHECK(exact->gil == 90U);
    for (const char* bad : { "0", "08070451008989298689", "18446744073709551616", "8070451008989298689x", "-1" })
    {
        INFO(bad);
        lua["repairInstance"] = bad;
        CHECK_FALSE(dispatch());
    }
    lua["repairInstance"] = 1.0;
    CHECK_FALSE(dispatch());
    lua["repairInstance"] = 8070451008989298689.0;
    CHECK_FALSE(dispatch());
    lua["repairInstance"] = "18446744073709551615";
    const auto upper      = dispatch();
    REQUIRE(upper);
    CHECK(upper->serverItemId == 18446744073709551615ULL);
    lua["repairInstance"] = "8070451008989298689";
    lua["repairFraction"] = true;
    CHECK_FALSE(dispatch());
    lua["repairFraction"] = false;
    lua["repairOverflow"] = true;
    CHECK_FALSE(dispatch());
    lua["repairOverflow"]  = false;
    lua["repairNonfinite"] = true;
    CHECK_FALSE(dispatch());
    lua["repairNonfinite"] = false;
    lua["repairQuality"]   = true;
    CHECK_FALSE(dispatch());
    lua["repairQuality"]  = false;
    lua["repairOldArity"] = true;
    CHECK_FALSE(dispatch());
}
