#include "actor/script/script_actors.h"
#include "grand_company.h"
#include "harness/level_growth_harness.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_application.h"
#include "inventory/armoire_persistence.h"
#include "map/map_runtime_inventory.h"
#include "map/map_runtime_movement.h"
#include "map_lua_runtime_tests_common.h"
#include "protocol/game/s2c/0x0196_set_special_event_work.h"
#include "zone/zone_definitions.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>
#include <set>
#include <sol/sol.hpp>

using namespace bahamut::test::map_lua_runtime;

// Helpers below are used by this domain only, so they carry internal
// linkage; anything a second domain needs lives in
// map_lua_runtime_tests_common.h instead of being copied here.

static std::vector<std::uint8_t> LuaNilTail()
{
    std::vector<std::uint8_t> bytes;
    AppendLuaNil(bytes);
    AppendLuaEnd(bytes);
    return bytes;
}

static std::vector<std::uint8_t> LuaSellConfirmTailWith(std::int32_t quantity, std::int32_t slot)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaNumber(bytes, 1);
    AppendLuaNumber(bytes, quantity);
    AppendLuaNil(bytes);
    AppendLuaNil(bytes);
    AppendLuaNumber(bytes, slot);
    AppendLuaEnd(bytes);
    return bytes;
}

static std::vector<std::uint8_t> LuaSellConfirmTail()
{
    return LuaSellConfirmTailWith(2, 1);
}

[[nodiscard]] static bool IsGameMessageWithActor(const bahamut::protocol::SubPacket& packet)
{
    std::optional<std::uint16_t> gameOpcode = packet.GameOpcode();
    if (!gameOpcode.has_value())
    {
        return false;
    }

    switch (static_cast<bahamut::protocol::MapServerOpcode>(*gameOpcode))
    {
        case bahamut::protocol::MapServerOpcode::GameMessageWithActor1:
        case bahamut::protocol::MapServerOpcode::GameMessageWithActor2:
        case bahamut::protocol::MapServerOpcode::GameMessageWithActor3:
        case bahamut::protocol::MapServerOpcode::GameMessageWithActor4:
        case bahamut::protocol::MapServerOpcode::GameMessageWithActor5:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] static bool ContainsGameMessageWithActorTextId(
    const bahamut::map::MapRuntimeResult& result,
    std::uint16_t                         textId)
{
    return std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [textId](const bahamut::protocol::SubPacket& packet)
        {
            return IsGameMessageWithActor(packet) && packet.payload.size() > bahamut::protocol::map::kGameMessageWithActorTextIdOffset + 1 && ReadUInt16At(packet.payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == textId;
        });
}

static std::filesystem::path CollideScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_collide";
}

static bahamut::map::MapSession MakeGcShopSession(
    std::uint8_t  gcCurrent,
    std::uint32_t gilQuantity,
    std::uint32_t sealQuantity)
{
    bahamut::map::MapSession session = MakeSession();
    session.character->gcCurrent     = gcCurrent;
    session.character->itemPackages.clear();

    bahamut::map::CharacterItemPackage normalPackage;
    normalPackage.packageId = bahamut::map::kCharacterItemPackageNormal;
    session.character->itemPackages.push_back(std::move(normalPackage));

    bahamut::map::CharacterItemPackage currencyPackage;
    currencyPackage.packageId = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    if (gilQuantity > 0)
    {
        currencyPackage.items.push_back(
            MakeInventoryItem(0x600000, 1000001, gilQuantity));
    }
    if (sealQuantity > 0)
    {
        currencyPackage.items.push_back(
            MakeInventoryItem(0x600001, 1000200U + gcCurrent, sealQuantity));
    }
    session.character->itemPackages.push_back(std::move(currencyPackage));

    return session;
}

// Actor class id 1600011 mirrors the production row in the PopulaceShopSalesman.lua
// shopInfo table, scripts/actor_templates/populace/shop/:
// [1600011] = {1, -8, 0, 1001} -- an itemShop (category 0) with shopPack 1001.
static bahamut::map::MapLuaStaticActorEntry MakeProductionShopSalesmanActor(std::uint32_t actorId)
{
    return bahamut::map::MapLuaStaticActorEntry{
        actorId,
        "shop_salesman",
        1600011,
        "chara/npc/populace/shop/PopulaceShopSalesman",
        "PopulaceShopSalesman"
    };
}

static bahamut::map::MapLuaStaticActorEntry MakeCollideAlphaActor(std::uint32_t actorId)
{
    return bahamut::map::MapLuaStaticActorEntry{
        actorId,
        "CollideAlpha",
        1234501,
        "chara/npc/populace/PopulaceCollideAlpha",
        "PopulaceCollideAlpha"
    };
}

static bahamut::map::MapLuaStaticActorEntry MakeBlackMarketeerActor(std::uint32_t actorId)
{
    return bahamut::map::MapLuaStaticActorEntry{
        actorId,
        "BlackMarketeer",
        1500293,
        "chara/npc/populace/PopulaceBlackMarketeer",
        "PopulaceBlackMarketeer"
    };
}

static bahamut::map::MapLuaStaticActorEntry MakeCompanyShopActor(std::uint32_t actorId)
{
    return bahamut::map::MapLuaStaticActorEntry{
        actorId,
        "CompanyShop",
        1500202,
        "chara/npc/populace/PopulaceCompanyShop",
        "PopulaceCompanyShop"
    };
}

static void RunShopSalesmanBuySelect(
    const std::vector<std::uint8_t>& buyTail,
    bahamut::map::MapRuntimeResult&  purchaseResultOut)
{
    // Drive the PRODUCTION script (scripts/actor_templates/populace/shop/
    // PopulaceShopSalesman.lua) so a guard deleted from production, not just
    // the fixture copy, fails this test. Actor class id 1600011 and shop row
    // 1001001 mirror the PopulaceShopSalesman.lua shopInfo table and sql/shop_items.sql
    // (Maiden Carp, price 67, sql/item.sql row 3011106).
    const std::uint32_t                              actorId = bahamut::map::MakeNpcActorId(23001, 9);
    bahamut::lua::LuaHost                            host(ProjectScriptsRoot());
    const std::vector<bahamut::map::MapLuaItemEntry> items = {
        { 3011106, "Maiden Carp", "Normal/FoodItem", 99, 14, false, false }
    };
    sol::state_view stockState(host.RawState());
    REQUIRE(stockState.safe_script(
                          "package.loaded['data/shops'] = { [1001] = { [1001001] = { itemId = 3011106, itemQuality = 1, price = 67 } } }",
                          sol::script_pass_on_error)
                .valid());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        {},
        { MakeProductionShopSalesmanActor(actorId) },
        items,
        {},
        {},
        {});
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> packets = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail())
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : packets)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "salesman buy setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "salesman buy setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> purchaseUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, buyTail);
    BAHAMUT_REQUIRE(purchaseUpdate.has_value(), "salesman buy select packet should build");

    purchaseResultOut = ProcessClientSubPacket(runtime, *purchaseUpdate);
}

static void RunShopSalesmanSellConfirm(
    const std::vector<std::uint8_t>& confirmTail,
    bahamut::map::MapRuntimeResult&  sellResultOut)
{
    const std::uint32_t                              actorId = bahamut::map::MakeNpcActorId(23001, 9);
    bahamut::lua::LuaHost                            host(ShopSalesmanScriptsRoot());
    const std::vector<bahamut::map::MapLuaItemEntry> items = {
        { 8040001, "practice sword", "weapon", 99, 10, false, false }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host, {}, { MakeShopSalesmanActor(actorId) }, items);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> packets = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 2 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 1, 2, 1, 0, 1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNilTail())
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : packets)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "salesman sell setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "salesman sell setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> sellUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, confirmTail);
    BAHAMUT_REQUIRE(sellUpdate.has_value(), "salesman sell commit packet should build");

    sellResultOut = ProcessClientSubPacket(runtime, *sellUpdate);
}

TEST_CASE("Armoire inn entry replays the desk transfer and streams the armoire in the inn", "[map][armoire][map-lua-runtime-shop-bridge]")
{
    using namespace bahamut::map;
    using bahamut::protocol::MapServerOpcode;
    const auto zones = QueryZoneDefinitions{}.GetZoneDefinitions();
    REQUIRE(zones.Succeeded());
    auto registry = BuildZoneRegistry(zones.zones);
    REQUIRE(registry.Succeeded());
    REQUIRE(registry.registry.has_value());
    auto&      zoneRegistry = *registry.registry;
    const auto spawns       = QueryScriptActors{}.GetScriptActors();
    REQUIRE(spawns.Succeeded());
    const auto lookup = BuildScriptActorLookup(spawns.spawns, zoneRegistry);
    REQUIRE(lookup.Succeeded());
    std::vector<ScriptActorSpawnDefinition> definitions;
    for (const std::uint32_t zoneId : { 209U, 244U })
    {
        const auto spawnResult = QueryScriptActors{}.GetActorSpawnDefinitions(zoneRegistry, zoneId);
        REQUIRE(spawnResult.Succeeded());
        REQUIRE_FALSE(spawnResult.definitions.empty());
        definitions.insert(definitions.end(), spawnResult.definitions.begin(), spawnResult.definitions.end());
    }
    const auto findDefinition = [&](std::string_view uniqueId)
    {
        return std::find_if(definitions.begin(), definitions.end(), [&](const auto& definition)
                            {
                                return definition.uniqueId == uniqueId;
                            });
    };
    const auto* kopuru  = lookup.lookup.FindByUniqueId("Kopuru_Fupuru");
    const auto* armoire = lookup.lookup.FindByUniqueId("Inn_Uld_Itemstorage");
    REQUIRE(kopuru != nullptr);
    REQUIRE(armoire != nullptr);
    const auto deskDefinition    = findDefinition("Kopuru_Fupuru");
    const auto armoireDefinition = findDefinition("Inn_Uld_Itemstorage");
    REQUIRE(deskDefinition != definitions.end());
    REQUIRE(armoireDefinition != definitions.end());
    REQUIRE(kopuru->spawn.spawnId == 243);
    REQUIRE(deskDefinition->actorId == kopuru->actorId);
    REQUIRE(deskDefinition->actorClassId == 1002047);
    REQUIRE(deskDefinition->zoneId == 209);
    REQUIRE(deskDefinition->privateAreaName.empty());
    REQUIRE(deskDefinition->privateAreaLevel == 0);
    REQUIRE(armoire->spawn.spawnId == 620);
    REQUIRE(armoireDefinition->actorId == armoire->actorId);
    REQUIRE(armoireDefinition->actorClassId == 1200376);
    REQUIRE(armoireDefinition->zoneId == 244);
    REQUIRE(armoireDefinition->privateAreaName.empty());
    REQUIRE(armoireDefinition->privateAreaLevel == 0);
    REQUIRE(NearlyEqual(armoireDefinition->position.x, 3.300));
    REQUIRE(NearlyEqual(armoireDefinition->position.y, -0.100));
    REQUIRE(NearlyEqual(armoireDefinition->position.z, 7.000));
    REQUIRE(NearlyEqual(armoireDefinition->position.rotation, 0.000));

    auto  seed              = MakeSession();
    auto& character         = *seed.character;
    character.id            = 0;
    character.currentZoneId = 209;
    character.position      = kopuru->spawn.position;
    character.currentPrivateArea.reset();
    character.currentPrivateAreaType = 0;
    character.scenarioQuests.clear();
    character.completedQuests.clear();
    character.statusEffects.clear();
    character.itemPackages.clear();
    EnsureLoadedItemPackages(character);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    const auto                                                sessionId = dbInterface.db.character().id;
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    std::vector<MapLuaZoneEntry>                              luaZones;
    for (const auto& zone : zones.zones)
    {
        luaZones.push_back({ zone.id, zone.dayMusic, zone.zoneName, zone.placeName });
    }
    LuaHostMapRuntime lua(host, ProjectStaticActors(), BuildMapLuaScriptActorEntries(lookup.lookup), {}, luaZones);
    SeededMapRuntime  runtime(zoneRegistry, lua);
    runtime.SetRetainerRuntime(lookup.lookup);
    runtime.SetForcedInstanceActorSpawn(definitions);
    runtime.SetLevelGrowth(bahamut::tests::harness::MakeTestLevelGrowth());
    REQUIRE(runtime.ProcessSessionBegin({ sessionId, true }).Succeeded());
    auto* live = runtime.Sessions().GetSession(sessionId);
    REQUIRE(live != nullptr);
    REQUIRE(live->character.has_value());
    REQUIRE(live->streamedActorIds.empty());
    const auto isStreamed = [&](std::uint32_t actorId)
    {
        return std::find(live->streamedActorIds.begin(), live->streamedActorIds.end(), actorId) != live->streamedActorIds.end();
    };
    const auto actorPackets = [](std::uint32_t actorId, const MapRuntimeResult& first, const MapRuntimeResult& second)
    {
        std::vector<bahamut::protocol::SubPacket> packets;
        for (const auto* output : { &first.clientSends, &first.zoneInClientSends, &second.clientSends, &second.zoneInClientSends })
        {
            for (const auto& packet : *output)
            {
                if (packet.header.sourceId == actorId)
                {
                    packets.push_back(packet);
                }
            }
        }
        return packets;
    };
    const auto assertPublication = [](const auto& packets, std::uint8_t talkKind, std::string_view className)
    {
        const auto findPacket = [&](MapServerOpcode opcode)
        {
            return std::find_if(packets.begin(), packets.end(), [&](const auto& packet)
                                {
                                    return HasOpcode(packet, opcode);
                                });
        };
        const auto add = findPacket(MapServerOpcode::AddActor);
        REQUIRE(add != packets.end());
        REQUIRE(add->payload == std::vector<std::uint8_t>{ 8, 0, 0, 0, 0, 0, 0, 0 });
        const auto instantiate = findPacket(MapServerOpcode::ActorInstantiate);
        REQUIRE(instantiate != packets.end());
        REQUIRE(add < instantiate);
        REQUIRE(instantiate->payload.size() == 0x108);
        REQUIRE(ReadUInt16At(instantiate->payload, 0) == 0);
        REQUIRE(ReadUInt16At(instantiate->payload, 2) == 0x3040);
        REQUIRE(std::equal(className.begin(), className.end(), instantiate->payload.begin() + 0x24));
        REQUIRE(instantiate->payload[0x24 + className.size()] == 0);
        const auto talk = findPacket(MapServerOpcode::SetTalkEventCondition);
        REQUIRE(talk != packets.end());
        REQUIRE(talk->payload.size() == 0x28);
        REQUIRE(talk->payload[0] == talkKind);
        REQUIRE(talk->payload[1] == 0);
        const std::string_view talkDefault = "talkDefault";
        REQUIRE(std::equal(talkDefault.begin(), talkDefault.end(), talk->payload.begin() + 2));
        REQUIRE(talk->payload[2 + talkDefault.size()] == 0);
        REQUIRE(std::any_of(packets.begin(), packets.end(), [&](const auto& packet)
                            {
                                return HasOpcode(packet, MapServerOpcode::SetEventStatus) && packet.payload.size() == 0x28 &&
                                       ReadUInt32At(packet.payload, 0) == 1 && packet.payload[4] == 1 &&
                                       std::equal(talkDefault.begin(), talkDefault.end(), packet.payload.begin() + 5) &&
                                       packet.payload[5 + talkDefault.size()] == 0;
                            }));
    };
    const std::array<std::uint8_t, 8> language = { 0, 0, 0, 0, 1, 0, 0, 0 };
    const auto                        login    = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login), sessionId, language);
    const std::array<std::uint8_t, 8> completePayload = { 1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF };
    const auto                        complete        = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ZoneInComplete), sessionId, completePayload);
    REQUIRE(login.has_value());
    REQUIRE(complete.has_value());
    const auto loggedIn = ProcessClientSubPacket(runtime, *login);
    REQUIRE(loggedIn.Succeeded());
    const auto arrived = ProcessClientSubPacket(runtime, *complete);
    REQUIRE(arrived.Succeeded());
    REQUIRE(live->zoneInComplete);
    REQUIRE(isStreamed(kopuru->actorId));
    REQUIRE_FALSE(isStreamed(armoire->actorId));
    assertPublication(actorPackets(kopuru->actorId, loggedIn, arrived), 4, deskDefinition->className);
    REQUIRE(actorPackets(armoire->actorId, loggedIn, arrived).empty());

    const auto deskStart = BuildEventStartPacket(sessionId, kopuru->actorId, kopuru->actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    REQUIRE(deskStart.has_value());
    const auto deskMenu = ProcessClientSubPacket(runtime, *deskStart);
    REQUIRE(deskMenu.Succeeded());
    REQUIRE(ContainsRunEventFunction(deskMenu, "delegateEvent"));
    REQUIRE(ContainsOpcodeWithString(deskMenu, MapServerOpcode::RunEventFunction, "defaultTalkWithInn_Desk_2"));
    REQUIRE(live->currentEventOwner == kopuru->actorId);
    REQUIRE(live->currentEventType == 3);
    REQUIRE(live->currentEventName == "talkDefault");
    REQUIRE(live->eventCoroutineWait.has_value());
    REQUIRE(live->eventCoroutineWait->eventOwner == kopuru->actorId);
    REQUIRE(live->eventCoroutineWait->eventType == 3);
    REQUIRE(live->eventCoroutineWait->eventName == "talkDefault");
    REQUIRE_FALSE(live->eventCoroutineWait->expectedEventStart.has_value());
    const auto enter = BuildEventUpdatePacket(sessionId, kopuru->actorId, 0x411, 0x511, 0x611, live->currentEventType, LuaNumberTail({ 1 }));
    REQUIRE(enter.has_value());
    const auto moved = ProcessClientSubPacket(runtime, *enter);
    REQUIRE(moved.Succeeded());
    REQUIRE(moved.zoneInPlans.size() == 1);
    REQUIRE(moved.zoneInPlans.front().kind == ZoneInKind::Transfer);
    REQUIRE(moved.zoneInPlans.front().zoneId == 244);
    REQUIRE(moved.zoneInPlans.front().spawnType == 15);
    REQUIRE_FALSE(moved.zoneInPlans.front().privateArea.has_value());
    REQUIRE(moved.zoneInPlans.front().privateAreaType == 0);
    REQUIRE(live->zoneId == 244);
    REQUIRE(live->character->currentZoneId == 244);
    REQUIRE(NearlyEqual(live->character->position.x, 0.048));
    REQUIRE(NearlyEqual(live->character->position.y, 0.000));
    REQUIRE(NearlyEqual(live->character->position.z, -5.737));
    REQUIRE(NearlyEqual(live->character->position.rotation, 0.000));
    REQUIRE_FALSE(live->character->currentPrivateArea.has_value());
    REQUIRE(live->character->currentPrivateAreaType == 0);
    REQUIRE(live->currentContentGroupId == 0);
    REQUIRE(live->pendingZoneIn.has_value());
    REQUIRE(live->pendingZoneIn->zoneId == 244);
    REQUIRE(live->pendingZoneIn->spawnType == 15);
    REQUIRE(ContainsOpcode(moved, MapServerOpcode::EndEvent));
    REQUIRE(live->currentEventOwner == 0);
    REQUIRE(live->currentEventName.empty());
    REQUIRE_FALSE(live->eventCoroutineWait.has_value());
    const auto innArrived = ProcessClientSubPacket(runtime, *complete);
    REQUIRE(innArrived.Succeeded());
    REQUIRE(live->zoneInComplete);
    REQUIRE_FALSE(live->pendingZoneIn.has_value());
    REQUIRE(isStreamed(armoire->actorId));
    REQUIRE_FALSE(isStreamed(kopuru->actorId));
    const auto deliveredArmoire = actorPackets(armoire->actorId, moved, innArrived);
    assertPublication(deliveredArmoire, 1, "ObjectItemStorage");
    const auto position = std::find_if(deliveredArmoire.begin(), deliveredArmoire.end(), [](const auto& packet)
                                       {
                                           return HasOpcode(packet, MapServerOpcode::SetActorPosition);
                                       });
    REQUIRE(position != deliveredArmoire.end());
    REQUIRE(position->payload.size() == 0x28);
    REQUIRE(ReadUInt32At(position->payload, 4) == armoire->actorId);
    REQUIRE(NearlyEqual(ReadFloat32At(position->payload, 8), 3.300));
    REQUIRE(NearlyEqual(ReadFloat32At(position->payload, 12), -0.100));
    REQUIRE(NearlyEqual(ReadFloat32At(position->payload, 16), 7.000));
    REQUIRE(NearlyEqual(ReadFloat32At(position->payload, 20), 0.000));

    const auto storageStart = BuildEventStartPacket(sessionId, armoire->actorId, armoire->actorId, 0x412, 0x512, 3, "talkDefault", { 0x0F });
    REQUIRE(storageStart.has_value());
    const auto opened = ProcessClientSubPacket(runtime, *storageStart);
    REQUIRE(opened.Succeeded());
    REQUIRE(live->currentEventOwner == armoire->actorId);
    REQUIRE(live->currentEventType == 3);
    REQUIRE(live->currentEventName == "talkDefault");
    REQUIRE(live->eventCoroutineWait.has_value());
    REQUIRE(live->eventCoroutineWait->eventOwner == armoire->actorId);
    REQUIRE(live->eventCoroutineWait->eventType == 3);
    REQUIRE(live->eventCoroutineWait->eventName == "talkDefault");
    REQUIRE_FALSE(live->eventCoroutineWait->expectedEventStart.has_value());
    REQUIRE(live->savedArmoire.has_value());
    REQUIRE(live->savedArmoire->storedIds.empty());
    const auto projection = std::find_if(opened.clientSends.begin(), opened.clientSends.end(), [](const auto& packet)
                                         {
                                             return HasOpcode(packet, MapServerOpcode::SetPlayerItemStorage);
                                         });
    REQUIRE(projection != opened.clientSends.end());
    REQUIRE(projection->header.targetId == sessionId);
    REQUIRE(projection->header.sourceId == live->character->id);
    REQUIRE(projection->payload == std::vector<std::uint8_t>(0x30, 0));
    const auto menu = std::find_if(opened.clientSends.begin(), opened.clientSends.end(), [](const auto& packet)
                                   {
                                       return HasOpcode(packet, MapServerOpcode::RunEventFunction) && PayloadContainsString(packet, "storageMenu");
                                   });
    REQUIRE(menu != opened.clientSends.end());
    REQUIRE(projection < menu);
    const auto cancel = BuildEventUpdatePacket(sessionId, armoire->actorId, 0x413, 0x513, 0x613, live->currentEventType, LuaNilTail());
    REQUIRE(cancel.has_value());
    const auto closed = ProcessClientSubPacket(runtime, *cancel);
    REQUIRE(closed.Succeeded());
    REQUIRE(ContainsOpcode(closed, MapServerOpcode::EndEvent));
    REQUIRE(live->currentEventOwner == 0);
    REQUIRE_FALSE(live->eventCoroutineWait.has_value());
    REQUIRE(live->savedArmoire->storedIds.empty());
}

TEST_CASE("Armoire production event route settles store and retrieve through the event result packet sink", "[map][armoire][map-lua-runtime-shop-bridge]")
{
    using namespace bahamut::map;
    using bahamut::protocol::MapServerOpcode;
    INFO("production ObjectItemStorage, seeded Gridania inn placement");
    ZoneRegistry   zones;
    ZoneDefinition zone;
    zone.id        = 244;
    zone.zoneName  = "prv0Inn01";
    zone.classPath = "/Area/Zone/ZoneMasterPrvI0";
    zone.isInn     = true;
    REQUIRE(zones.AddZone(zone) == ZoneRegistryError::None);
    ScriptActorSpawn spawn;
    spawn.spawnId      = 538;
    spawn.actorClassId = 1200376;
    spawn.uniqueId     = "Inn_Grid_Itemstorage";
    spawn.zoneId       = 244;
    spawn.position     = { 164.910, -0.100, 167.030, 0.050 };
    spawn.classPath    = "/Chara/Npc/Object/ObjectItemStorage";
    spawn.className    = "ObjectItemStorage";
    auto lookup        = BuildScriptActorLookup(std::array{ spawn }, zones);
    REQUIRE(lookup.Succeeded());
    const auto actorId            = lookup.lookup.Entries().front().actorId;
    auto       seed               = MakeSession();
    seed.character->currentZoneId = 244;
    seed.character->position      = spawn.position;
    seed.character->itemPackages  = { { kCharacterItemPackageNormal,
                                        { { 7000, 8013501, 1, 3, CharacterItemModifiers{ 13900 } } } } };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    MapLuaItemEntry                                           item{ 8013501, "reindeer antlers", "equipment", 1, 0, true, true };
    item.durability = 13900;
    LuaHostMapRuntime lua(host, {}, BuildMapLuaScriptActorEntries(lookup.lookup), { item });
    SeededMapRuntime  runtime(zones, lua);
    runtime.SetRetainerRuntime(lookup.lookup);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
    auto* live = runtime.Sessions().GetSession(0x100);
    REQUIRE(live != nullptr);
    const auto start = [&]()
    {
        const auto packet = BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(runtime, *packet);
    };
    const auto update = [&](const std::vector<std::uint8_t>& tail)
    {
        const auto packet = BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, tail);
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(runtime, *packet);
    };
    const auto snapshot = [&]()
    {
        std::array<std::vector<std::vector<std::string>>, 2> image;
        const std::array<std::string, 2>                     queries{
            "SELECT inventory.item_package,inventory.slot,item.id,item.item_id,item.quantity,item.quality FROM chara_inventory AS inventory JOIN item_instances AS item ON item.id=inventory.item_instance_id WHERE inventory.character_id=? ORDER BY inventory.item_package,inventory.slot",
            "SELECT item_id FROM chara_armoire WHERE character_id=? ORDER BY item_id"
        };
        for (std::size_t index = 0; index < queries.size(); ++index)
        {
            auto rows = bahamut::db::PreparedStmt(queries[index], live->character->id);
            REQUIRE(rows != nullptr);
            while (rows->Next())
            {
                auto& row = image[index].emplace_back();
                for (std::uint32_t column = 0; column < rows->ColumnCount(); ++column)
                {
                    row.push_back(rows->Get<std::string>(column));
                }
            }
        }
        return image;
    };
    const auto itemSetWriteCount = [&]()
    {
        return std::count_if(dbInterface.db.calls().begin(), dbInterface.db.calls().end(), [](const auto& call)
                             {
                                 return (call.query.starts_with("INSERT") || call.query.starts_with("UPDATE") || call.query.starts_with("DELETE")) &&
                                        (call.query.find("item_") != std::string::npos || call.query.find("chara_inventory") != std::string::npos || call.query.find("chara_armoire") != std::string::npos);
                             });
    };

    SECTION("store and retrieve use the event result packet sink")
    {
        const auto opened     = start();
        const auto projection = std::find_if(opened.clientSends.begin(), opened.clientSends.end(), [](const auto& packet)
                                             {
                                                 return HasOpcode(packet, MapServerOpcode::SetPlayerItemStorage);
                                             });
        REQUIRE(projection != opened.clientSends.end());
        REQUIRE(projection->header.targetId == 0x100);
        REQUIRE(projection->header.sourceId == live->character->id);
        REQUIRE(ContainsRunEventFunction(opened, "storageMenu"));
        const auto menu = std::find_if(opened.clientSends.begin(), opened.clientSends.end(), [](const auto& packet)
                                       {
                                           return HasOpcode(packet, MapServerOpcode::RunEventFunction);
                                       });
        REQUIRE(projection < menu);
        for (int mode : { 1, 2 })
        {
            INFO("menu mode " << mode);
            if (mode == 2)
            {
                static_cast<void>(start());
            }
            REQUIRE(ContainsRunEventFunction(update(LuaNumberTail({ mode })), "selectCategory"));
            REQUIRE(ContainsRunEventFunction(update(LuaNumberTail({ 1 })), mode == 1 ? "selectStoreItem" : "selectReceiveItem"));
            const auto settled = update(LuaNumberTail({ 8013501 }));
            for (const auto& inventoryItem : live->character->itemPackages.front().items)
            {
                dbInterface.db.TrackServerItemIdForCleanup(live->character->id, inventoryItem.serverItemId);
            }
            const auto image            = snapshot();
            const auto ownedCount       = std::count_if(image[0].begin(), image[0].end(), [](const auto& row)
                                                        {
                                                      return row[3] == "8013501";
                                                        });
            const auto entitlementCount = std::count(image[1].begin(), image[1].end(), std::vector<std::string>{ "8013501" });
            REQUIRE(ownedCount == (mode == 1 ? 0 : 1));
            REQUIRE(entitlementCount == (mode == 1 ? 1 : 0));
            REQUIRE(ContainsOpcode(settled, MapServerOpcode::SetPlayerItemStorage));
            REQUIRE(ContainsOpcode(settled, MapServerOpcode::EndEvent));
        }
    }
    SECTION("nil and cancel at each step preserve both saved halves")
    {
        const auto before = snapshot();
        for (int step = 0; step < 3; ++step)
        {
            for (bool nil : { true, false })
            {
                INFO("cancel step " << step << ", nil " << nil);
                static_cast<void>(start());
                if (step > 0)
                {
                    static_cast<void>(update(LuaNumberTail({ 1 })));
                }
                if (step > 1)
                {
                    static_cast<void>(update(LuaNumberTail({ 1 })));
                }
                const auto closed = update(nil ? LuaNilTail() : LuaNumberTail({ 0 }));
                REQUIRE(snapshot() == before);
                REQUIRE(itemSetWriteCount() == 0);
                REQUIRE(ContainsOpcode(closed, MapServerOpcode::EndEvent));
            }
        }
    }
    SECTION("category 5 returns to storageMenu")
    {
        static_cast<void>(start());
        static_cast<void>(update(LuaNumberTail({ 1 })));
        REQUIRE(ContainsRunEventFunction(update(LuaNumberTail({ 5 })), "storageMenu"));
    }
    SECTION("stale event owner cannot settle a retained widget")
    {
        static_cast<void>(start());
        static_cast<void>(update(LuaNumberTail({ 1 })));
        static_cast<void>(update(LuaNumberTail({ 1 })));
        const auto       before = snapshot();
        MapRuntimeResult dispatch;
        const auto       handler = runtime.Inventory().MakeArmoireHandlerForSession(dispatch, *live, actorId);
        live->currentEventOwner  = actorId + 1;
        REQUIRE(!handler({ MapLuaArmoireOperation::Store, live->character->id, 8013501 }).success);
        static_cast<void>(update(LuaNumberTail({ 8013501 })));
        REQUIRE(snapshot() == before);
        REQUIRE(itemSetWriteCount() == 0);
    }
    SECTION("bindings reject malformed arguments and an absent handler")
    {
        sol::state_view state(host.RawState());
        unsigned        handlerCalls = 0;
        for (const std::string call : { "openArmoire(1)", "storeArmoireItem()", "storeArmoireItem(8013501, 1)", "retrieveArmoireItem()", "retrieveArmoireItem(8013501, 1)", "storeArmoireItem(8013501.5)", "retrieveArmoireItem(8013501.5)", "storeArmoireItem(0/0)", "retrieveArmoireItem(math.huge)", "storeArmoireItem('8013501')", "openArmoire()", "storeArmoireItem(8013501)", "retrieveArmoireItem(8013501)" })
        {
            INFO(call);
            MapLuaDispatchContext context{ *live };
            context.armoireHandler = [&](const MapLuaArmoireRequest&) -> MapLuaArmoireResult
            {
                ++handlerCalls;
                return { true, ArmoireReason::None };
            };
            if (call == "openArmoire()" || call == "storeArmoireItem(8013501)" || call == "retrieveArmoireItem(8013501)")
            {
                context.armoireHandler = {};
            }
            host.SetHandleResolver(std::make_shared<MapLuaHandleResolver>(std::move(context)));
            host.Handles().PushHandle(host.RawState(), bahamut::lua::LuaHandleKey::Entity({ live->character->id }));
            lua_setglobal(host.RawState(), "armoireBindingPlayer");
            REQUIRE(state.safe_script(
                             "armoireBindingResult = armoireBindingPlayer:" + call,
                             sol::script_pass_on_error)
                        .valid());
            REQUIRE(state["armoireBindingResult"]["success"].get<bool>() == false);
            REQUIRE(handlerCalls == 0);
            REQUIRE(itemSetWriteCount() == 0);
        }
    }
}

TEST_CASE("Armoire session replacement after a save publishes nothing to the old generation", "[map][armoire][map-lua-runtime-shop-bridge]")
{
    using namespace bahamut::map;
    using bahamut::protocol::MapServerOpcode;
    INFO("existing session end/begin fence prevents Armoire application and publication after save replacement");
    ZoneRegistry   zones;
    ZoneDefinition zone;
    zone.id        = 244;
    zone.zoneName  = "prv0Inn01";
    zone.classPath = "/Area/Zone/ZoneMasterPrvI0";
    zone.isInn     = true;
    REQUIRE(zones.AddZone(zone) == ZoneRegistryError::None);
    ScriptActorSpawn spawn;
    spawn.spawnId      = 538;
    spawn.actorClassId = 1200376;
    spawn.uniqueId     = "Inn_Grid_Itemstorage";
    spawn.zoneId       = 244;
    spawn.position     = { 164.910, -0.100, 167.030, 0.050 };
    spawn.classPath    = "/Chara/Npc/Object/ObjectItemStorage";
    spawn.className    = "ObjectItemStorage";
    const auto lookup  = BuildScriptActorLookup(std::array{ spawn }, zones);
    REQUIRE(lookup.Succeeded());
    const auto actorId            = lookup.lookup.Entries().front().actorId;
    auto       seed               = MakeSession();
    seed.character->currentZoneId = 244;
    seed.character->position      = spawn.position;
    seed.character->itemPackages  = { { kCharacterItemPackageNormal,
                                        { { 7000, 8013501, 1, 3, CharacterItemModifiers{ 13900 } } } } };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    const auto                                                characterId = dbInterface.db.character().id;
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    MapLuaItemEntry                                           item{ 8013501, "reindeer antlers", "equipment", 1, 0, true, true };
    item.durability = 13900;
    LuaHostMapRuntime lua(host, {}, BuildMapLuaScriptActorEntries(lookup.lookup), { item });
    SeededMapRuntime  runtime(zones, lua);
    runtime.SetRetainerRuntime(lookup.lookup);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
    const auto start = [&]()
    {
        const auto packet = BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(runtime, *packet);
    };
    const auto update = [&](const std::vector<std::uint8_t>& tail)
    {
        const auto packet = BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, tail);
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(runtime, *packet);
    };
    const auto snapshot = [&]()
    {
        std::array<std::vector<std::vector<std::string>>, 2> image;
        const std::array<std::string, 2>                     queries{
            "SELECT inventory.slot,item.id,item.item_id,item.quantity,item.quality FROM chara_inventory AS inventory "
            "JOIN item_instances AS item ON item.id=inventory.item_instance_id WHERE inventory.character_id=? ORDER BY inventory.slot",
            "SELECT item_id FROM chara_armoire WHERE character_id=? ORDER BY item_id"
        };
        for (std::size_t index = 0; index < queries.size(); ++index)
        {
            auto rows = bahamut::db::PreparedStmt(queries[index], characterId);
            REQUIRE(rows != nullptr);
            while (rows->Next())
            {
                auto& row = image[index].emplace_back();
                for (std::uint32_t column = 0; column < rows->ColumnCount(); ++column)
                {
                    row.push_back(rows->Get<std::string>(column));
                }
            }
        }
        return image;
    };
    const auto itemSetWriteCount = [&]()
    {
        return std::count_if(dbInterface.db.calls().begin(), dbInterface.db.calls().end(), [](const auto& call)
                             {
                                 return (call.query.starts_with("INSERT") || call.query.starts_with("UPDATE") || call.query.starts_with("DELETE")) &&
                                        (call.query.find("item_") != std::string::npos || call.query.find("chara_inventory") != std::string::npos || call.query.find("chara_armoire") != std::string::npos);
                             });
    };
    REQUIRE(ContainsRunEventFunction(start(), "storageMenu"));
    REQUIRE(ContainsRunEventFunction(update(LuaNumberTail({ 1 })), "selectCategory"));
    REQUIRE(ContainsRunEventFunction(update(LuaNumberTail({ 1 })), "selectStoreItem"));
    auto* live = runtime.Sessions().GetSession(0x100);
    REQUIRE(live != nullptr);
    const auto       generation       = live->registrationGeneration;
    const auto       writesBeforeSave = itemSetWriteCount();
    MapRuntimeResult dispatch;
    // The parked production widget supplies the identity for this native dispatch.
    const auto                                           handler = runtime.Inventory().MakeArmoireHandlerForSession(dispatch, *live, actorId);
    std::array<std::vector<std::vector<std::string>>, 2> savedSnapshot;
    decltype(itemSetWriteCount())                        writesAfterCommit = 0;
    bool                                                 replaced          = false;
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    dbInterface.db.onNextCommit([&]
                                {
                                    INFO("connector COMMIT precedes replacement and native publication");
                                    REQUIRE(runtime.Sessions().GetSession(0x100)->armoireHold);
                                    REQUIRE(dispatch.clientSends.empty());
                                    savedSnapshot = snapshot();
                                    REQUIRE(savedSnapshot[0].empty());
                                    REQUIRE(savedSnapshot[1] == std::vector<std::vector<std::string>>{ { "8013501" } });
                                    writesAfterCommit = itemSetWriteCount();
                                    REQUIRE(writesAfterCommit > writesBeforeSave);
                                    auto end                        = bahamut::ipc::SessionEnd{ 0x100 };
                                    end.worldRegistrationGeneration = runtime.Sessions().GetSession(0x100)->worldRegistrationGeneration;
                                    REQUIRE(runtime.ProcessSessionEnd(end).Succeeded());
                                    REQUIRE(runtime.Sessions().GetSession(0x100) == nullptr);
                                    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
                                    replaced = true;
                                });
    const auto result = handler({ MapLuaArmoireOperation::Store, characterId, 8013501 });
    REQUIRE(replaced);
    REQUIRE(!result.success);
    const auto& oldGenerationSends = dispatch.clientSends;
    REQUIRE(oldGenerationSends.empty());
    REQUIRE(runtime.DrainPendingSessionSends(0x100).empty());
    live = runtime.Sessions().GetSession(0x100);
    REQUIRE(live != nullptr);
    REQUIRE(live->registrationGeneration != generation);
    REQUIRE(!live->armoireHold);
    REQUIRE(!live->savedArmoire.has_value());
    const auto normal = std::find_if(live->character->itemPackages.begin(), live->character->itemPackages.end(), [](const auto& package)
                                     {
                                         return package.packageId == kCharacterItemPackageNormal;
                                     });
    REQUIRE(normal != live->character->itemPackages.end());
    REQUIRE(normal->items.empty());
    REQUIRE(snapshot() == savedSnapshot);
    REQUIRE(itemSetWriteCount() == writesAfterCommit);

    const auto opened = start();
    REQUIRE(ContainsRunEventFunction(opened, "storageMenu"));
    const auto projectionCount = std::count_if(opened.clientSends.begin(), opened.clientSends.end(), [](const auto& packet)
                                               {
                                                   return HasOpcode(packet, MapServerOpcode::SetPlayerItemStorage);
                                               });
    REQUIRE(projectionCount == 1);
    const auto projection = std::find_if(opened.clientSends.begin(), opened.clientSends.end(), [](const auto& packet)
                                         {
                                             return HasOpcode(packet, MapServerOpcode::SetPlayerItemStorage);
                                         });
    REQUIRE(projection != opened.clientSends.end());
    REQUIRE(projection->payload.size() == 0x30);
    const std::vector<std::uint8_t> decodedBits(projection->payload.begin(), projection->payload.begin() + 32);
    std::vector<std::uint8_t>       savedBits(32, 0);
    savedBits[0] = 1;
    REQUIRE(decodedBits == savedBits);
    REQUIRE(std::all_of(projection->payload.begin() + 32, projection->payload.end(), [](std::uint8_t byte)
                        {
                            return byte == 0;
                        }));
    REQUIRE(projection->header.sourceId == characterId);
    REQUIRE(projection->header.targetId == 0x100);
    REQUIRE(live->savedArmoire->storedIds == std::set<std::uint32_t>{ 8013501 });
    REQUIRE(!handler({ MapLuaArmoireOperation::Store, characterId, 8013501 }).success);
    runtime.TickInventoryReload();
    REQUIRE(runtime.DrainPendingSessionSends(0x100).empty());
    REQUIRE(snapshot() == savedSnapshot);
    REQUIRE(itemSetWriteCount() == writesAfterCommit);
}

TEST_CASE("Armoire ownership holds across different inn zones", "[map][armoire][map-lua-runtime-shop-bridge]")
{
    using namespace bahamut::map;
    using bahamut::protocol::MapServerOpcode;
    INFO("production ObjectItemStorage across all three seeded inn actors and fresh sessions");
    ZoneRegistry   zones;
    ZoneDefinition zone;
    zone.id        = 244;
    zone.zoneName  = "prv0Inn01";
    zone.classPath = "/Area/Zone/ZoneMasterPrvI0";
    zone.isInn     = true;
    REQUIRE(zones.AddZone(zone) == ZoneRegistryError::None);
    const auto actors = QueryScriptActors{}.GetScriptActors();
    REQUIRE(actors.Succeeded());
    const std::array<std::pair<std::uint32_t, std::string_view>, 3> expectedInns{
        std::pair{ 538U, "Inn_Grid_Itemstorage" },
        std::pair{ 619U, "Inn_Limsa_Itemstorage" },
        std::pair{ 620U, "Inn_Uld_Itemstorage" }
    };
    std::vector<ScriptActorSpawn> spawns;
    for (const auto& [spawnId, uniqueId] : expectedInns)
    {
        INFO(uniqueId);
        const auto found = std::find_if(actors.spawns.begin(), actors.spawns.end(), [spawnId](const auto& spawn)
                                        {
                                            return spawn.spawnId == spawnId;
                                        });
        REQUIRE(found != actors.spawns.end());
        REQUIRE(found->uniqueId == uniqueId);
        REQUIRE(found->actorClassId == 1200376);
        REQUIRE(found->zoneId == 244);
        spawns.push_back(*found);
    }
    const auto lookup = BuildScriptActorLookup(spawns, zones);
    REQUIRE(lookup.Succeeded());
    auto seed                     = MakeSession();
    seed.character->currentZoneId = 244;
    seed.character->position      = spawns.front().position;
    CharacterItemModifiers modifiers{ 13900 };
    modifiers.spiritbind         = 731;
    seed.character->itemPackages = { { kCharacterItemPackageNormal, { { 7000, 8013501, 1, 3, modifiers } } } };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    const auto                                                characterId = dbInterface.db.character().id;
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    MapLuaItemEntry                                           item{ 8013501, "reindeer antlers", "equipment", 1, 0, true, true };
    item.durability = 13900;
    LuaHostMapRuntime lua(host, {}, BuildMapLuaScriptActorEntries(lookup.lookup), { item });
    SeededMapRuntime  runtime(zones, lua);
    runtime.SetRetainerRuntime(lookup.lookup);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());

    const auto snapshot = [&]()
    {
        std::array<std::vector<std::vector<std::string>>, 2> image;
        const std::array<std::string, 2>                     queries{
            "SELECT inventory.item_package,inventory.slot,item.id,item.item_id,item.quantity,item.quality "
            "FROM chara_inventory AS inventory JOIN item_instances AS item ON item.id=inventory.item_instance_id "
            "WHERE inventory.character_id=? ORDER BY inventory.item_package,inventory.slot",
            "SELECT item_id FROM chara_armoire WHERE character_id=? ORDER BY item_id"
        };
        for (std::size_t index = 0; index < queries.size(); ++index)
        {
            auto rows = bahamut::db::PreparedStmt(queries[index], characterId);
            REQUIRE(rows != nullptr);
            while (rows->Next())
            {
                auto& row = image[index].emplace_back();
                for (std::uint32_t column = 0; column < rows->ColumnCount(); ++column)
                {
                    row.push_back(rows->Get<std::string>(column));
                }
            }
        }
        return image;
    };
    const auto itemSetWriteCount = [&]()
    {
        return std::count_if(dbInterface.db.calls().begin(), dbInterface.db.calls().end(), [](const auto& call)
                             {
                                 return (call.query.starts_with("INSERT") || call.query.starts_with("UPDATE") || call.query.starts_with("DELETE")) &&
                                        (call.query.find("item_") != std::string::npos || call.query.find("chara_inventory") != std::string::npos || call.query.find("chara_armoire") != std::string::npos);
                             });
    };
    const auto updatePacket = [&](std::uint32_t actorId, const std::vector<std::uint8_t>& tail)
    {
        const auto packet = BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, tail);
        REQUIRE(packet.has_value());
        return *packet;
    };

    // Each inn stores once and the next inn reclaims after a real logout/admission.
    for (std::size_t inn = 0; inn < spawns.size(); ++inn)
    {
        for (int mode : { 1, 2 })
        {
            const auto& spawn = spawns[(inn + (mode == 2 ? 1 : 0)) % spawns.size()];
            INFO("origin " << spawns[inn].uniqueId << ", current " << spawn.uniqueId << ", mode " << mode);
            auto* live = runtime.Sessions().GetSession(0x100);
            REQUIRE(live != nullptr);
            REQUIRE(live->character.has_value());
            live->character->position = spawn.position;
            const auto* actor         = lookup.lookup.FindByUniqueId(spawn.uniqueId);
            REQUIRE(actor != nullptr);
            const auto start = BuildEventStartPacket(0x100, actor->actorId, actor->actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
            REQUIRE(start.has_value());
            const auto writesBeforeOpen = itemSetWriteCount();
            const auto opened           = ProcessClientSubPacket(runtime, *start);
            REQUIRE(ContainsRunEventFunction(opened, "storageMenu"));
            const auto projection = std::find_if(opened.clientSends.begin(), opened.clientSends.end(), [](const auto& packet)
                                                 {
                                                     return HasOpcode(packet, MapServerOpcode::SetPlayerItemStorage);
                                                 });
            REQUIRE(projection != opened.clientSends.end());
            std::vector<std::uint8_t> expectedPayload(0x30, 0);
            expectedPayload[0] = mode == 2 ? 1 : 0;
            REQUIRE(projection->payload == expectedPayload);
            REQUIRE(projection->header.sourceId == characterId);
            REQUIRE(projection->header.targetId == 0x100);
            REQUIRE(itemSetWriteCount() == writesBeforeOpen);
            REQUIRE(live->savedArmoire.has_value());
            const std::set<std::uint32_t> expectedStoredIds = mode == 2 ? std::set<std::uint32_t>{ 8013501 }
                                                                        : std::set<std::uint32_t>{};
            REQUIRE(live->savedArmoire->storedIds == expectedStoredIds);
            REQUIRE(ContainsRunEventFunction(ProcessClientSubPacket(runtime, updatePacket(actor->actorId, LuaNumberTail({ mode }))), "selectCategory"));
            REQUIRE(ContainsRunEventFunction(ProcessClientSubPacket(runtime, updatePacket(actor->actorId, LuaNumberTail({ 1 }))),
                                             mode == 1 ? "selectStoreItem" : "selectReceiveItem"));
            const auto selection = updatePacket(actor->actorId, LuaNumberTail({ 8013501 }));
            const auto settled   = ProcessClientSubPacket(runtime, selection);
            for (const auto& package : live->character->itemPackages)
            {
                for (const auto& owned : package.items)
                {
                    dbInterface.db.TrackServerItemIdForCleanup(characterId, owned.serverItemId);
                }
            }
            const auto image            = snapshot();
            const auto ownedCount       = std::count_if(image[0].begin(), image[0].end(), [](const auto& row)
                                                        {
                                                      return row[3] == "8013501";
                                                        });
            const auto entitlementCount = std::count(image[1].begin(), image[1].end(), std::vector<std::string>{ "8013501" });
            REQUIRE(ownedCount == (mode == 1 ? 0 : 1));
            REQUIRE(entitlementCount == (mode == 1 ? 1 : 0));
            // The write counter must observe purchase, or the unchanged-count checks below are vacuous.
            REQUIRE(itemSetWriteCount() > writesBeforeOpen);
            REQUIRE(ContainsOpcode(settled, MapServerOpcode::EndEvent));
            const auto settledProjection = std::find_if(settled.clientSends.begin(), settled.clientSends.end(), [](const auto& packet)
                                                        {
                                                            return HasOpcode(packet, MapServerOpcode::SetPlayerItemStorage);
                                                        });
            REQUIRE(settledProjection != settled.clientSends.end());
            const auto projectionCount = std::count_if(settled.clientSends.begin(), settled.clientSends.end(), [](const auto& packet)
                                                       {
                                                           return HasOpcode(packet, MapServerOpcode::SetPlayerItemStorage);
                                                       });
            REQUIRE(projectionCount == 1);
            expectedPayload[0] = mode == 1 ? 1 : 0;
            REQUIRE(settledProjection->payload == expectedPayload);
            const auto inventoryEnd = std::find_if(settled.clientSends.begin(), settled.clientSends.end(), [](const auto& packet)
                                                   {
                                                       return HasOpcode(packet, MapServerOpcode::InventoryEndChange);
                                                   });
            const auto eventEnd     = std::find_if(settled.clientSends.begin(), settled.clientSends.end(), [](const auto& packet)
                                                   {
                                                   return HasOpcode(packet, MapServerOpcode::EndEvent);
                                                   });
            REQUIRE(inventoryEnd != settled.clientSends.end());
            REQUIRE(inventoryEnd < settledProjection);
            REQUIRE(settledProjection < eventEnd);
            if (mode == 2)
            {
                auto retrieved = bahamut::db::PreparedStmt(
                    "SELECT item.quality,modifiers.durability,modifiers.spiritbind,modifiers.main_quality,"
                    "modifiers.sub_quality1,modifiers.sub_quality2,modifiers.sub_quality3,"
                    "modifiers.param1,modifiers.param2,modifiers.param3,"
                    "modifiers.materia1,modifiers.materia2,modifiers.materia3,modifiers.materia4,modifiers.materia5 "
                    "FROM chara_inventory AS inventory JOIN item_instances AS item ON item.id=inventory.item_instance_id "
                    "JOIN item_instance_modifiers AS modifiers ON modifiers.item_instance_id=item.id "
                    "WHERE inventory.character_id=? AND item.item_id=8013501",
                    characterId);
                REQUIRE(retrieved != nullptr);
                REQUIRE(retrieved->Next());
                REQUIRE(retrieved->Get<unsigned>("quality") == 1);
                REQUIRE(retrieved->Get<unsigned>("durability") == 13900);
                REQUIRE(retrieved->Get<unsigned>("spiritbind") == 0);
                for (const std::string column : { "main_quality", "sub_quality1", "sub_quality2", "sub_quality3", "param1", "param2", "param3", "materia1", "materia2", "materia3", "materia4", "materia5" })
                {
                    INFO(column);
                    REQUIRE(retrieved->Get<unsigned>(column) == 0);
                }
                REQUIRE(!retrieved->Next());
            }

            const auto writesBeforeDuplicate = itemSetWriteCount();
            const auto duplicate             = ProcessClientSubPacket(runtime, selection);
            REQUIRE(itemSetWriteCount() == writesBeforeDuplicate);
            REQUIRE(snapshot() == image);
            REQUIRE(!ContainsOpcode(duplicate, MapServerOpcode::SetPlayerItemStorage));
            REQUIRE(!ContainsOpcode(duplicate, MapServerOpcode::InventoryBeginChange));

            const auto generation           = live->registrationGeneration;
            auto       end                  = bahamut::ipc::SessionEnd{ 0x100 };
            end.worldRegistrationGeneration = live->worldRegistrationGeneration;
            REQUIRE(runtime.ProcessSessionEnd(end).Succeeded());
            REQUIRE(runtime.Sessions().GetSession(0x100) == nullptr);
            REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
            live = runtime.Sessions().GetSession(0x100);
            REQUIRE(live != nullptr);
            REQUIRE(live->character.has_value());
            REQUIRE(live->registrationGeneration != generation);
            REQUIRE(!live->savedArmoire.has_value());
            REQUIRE(snapshot() == image);
            REQUIRE(itemSetWriteCount() == writesBeforeDuplicate);
            const auto normal = std::find_if(live->character->itemPackages.begin(), live->character->itemPackages.end(), [](const auto& package)
                                             {
                                                 return package.packageId == kCharacterItemPackageNormal;
                                             });
            REQUIRE(normal != live->character->itemPackages.end());
            const auto loadedOwnedCount = std::count_if(normal->items.begin(), normal->items.end(), [](const auto& owned)
                                                        {
                                                            return owned.itemId == 8013501;
                                                        });
            REQUIRE(loadedOwnedCount == (mode == 1 ? 0 : 1));
            if (mode == 2)
            {
                const auto owned = std::find_if(normal->items.begin(), normal->items.end(), [](const auto& candidate)
                                                {
                                                    return candidate.itemId == 8013501;
                                                });
                REQUIRE(owned != normal->items.end());
                REQUIRE(owned->quality == 1);
                REQUIRE(owned->modifiers.has_value());
                REQUIRE(owned->modifiers->durability == 13900);
                REQUIRE(owned->modifiers->spiritbind == 0);
            }
            // A closed widget result also has no authority in the replacement session.
            const auto closedResult = ProcessClientSubPacket(runtime, selection);
            REQUIRE(itemSetWriteCount() == writesBeforeDuplicate);
            REQUIRE(snapshot() == image);
            REQUIRE(!ContainsOpcode(closedResult, MapServerOpcode::SetPlayerItemStorage));
            REQUIRE(!ContainsOpcode(closedResult, MapServerOpcode::InventoryBeginChange));
        }
    }

    INFO("final relog must reopen with the consumed entitlement still absent");
    const auto* finalActor = lookup.lookup.FindByUniqueId("Inn_Grid_Itemstorage");
    REQUIRE(finalActor != nullptr);
    const auto finalStart = BuildEventStartPacket(0x100, finalActor->actorId, finalActor->actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    REQUIRE(finalStart.has_value());
    const auto finalImage            = snapshot();
    const auto writesBeforeFinalOpen = itemSetWriteCount();
    const auto finalOpen             = ProcessClientSubPacket(runtime, *finalStart);
    REQUIRE(ContainsRunEventFunction(finalOpen, "storageMenu"));
    const auto finalProjection = std::find_if(finalOpen.clientSends.begin(), finalOpen.clientSends.end(), [](const auto& packet)
                                              {
                                                  return HasOpcode(packet, MapServerOpcode::SetPlayerItemStorage);
                                              });
    REQUIRE(finalProjection != finalOpen.clientSends.end());
    const std::vector<std::uint8_t> emptyPayload(0x30, 0);
    REQUIRE(finalProjection->payload == emptyPayload);
    const auto closed = ProcessClientSubPacket(runtime, updatePacket(finalActor->actorId, LuaNilTail()));
    REQUIRE(ContainsOpcode(closed, MapServerOpcode::EndEvent));
    REQUIRE(snapshot() == finalImage);
    REQUIRE(itemSetWriteCount() == writesBeforeFinalOpen);
}

TEST_CASE("Map runtime bridges a Populace shop salesman buy cancel", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t      actorId        = bahamut::map::MakeNpcActorId(23001, 9);
    bahamut::map::MapSession fixtureSession = MakeShopSalesmanSession(100, false);
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::lua::LuaHost           host(ShopSalesmanScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        {},
        { MakeShopSalesmanActor(actorId) });
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> welcomeUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail());
    std::optional<bahamut::protocol::SubPacket> selectModeUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 1 }));
    std::optional<bahamut::protocol::SubPacket> openShopUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail());
    std::optional<bahamut::protocol::SubPacket> selectShopUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 0, 0 }));
    std::optional<bahamut::protocol::SubPacket> closeShopUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNilTail());
    std::optional<bahamut::protocol::SubPacket> finishUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaNilTail());

    BAHAMUT_REQUIRE((eventStart.has_value() && welcomeUpdate.has_value() && selectModeUpdate.has_value() && openShopUpdate.has_value() && selectShopUpdate.has_value() && closeShopUpdate.has_value() && finishUpdate.has_value()), "MapRuntime shop buy-cancel bridge packets should build");

    bahamut::map::MapRuntimeResult beginResult = runtime.ProcessSessionBegin(begin);
    bahamut::map::MapRuntimeResult startResult = ProcessClientSubPacket(runtime, *eventStart);
    bahamut::map::MapRuntimeResult welcomeResult =
        ProcessClientSubPacket(runtime, *welcomeUpdate);
    bahamut::map::MapRuntimeResult selectModeResult =
        ProcessClientSubPacket(runtime, *selectModeUpdate);
    bahamut::map::MapRuntimeResult openShopResult =
        ProcessClientSubPacket(runtime, *openShopUpdate);
    bahamut::map::MapRuntimeResult selectShopResult =
        ProcessClientSubPacket(runtime, *selectShopUpdate);
    bahamut::map::MapRuntimeResult closeShopResult =
        ProcessClientSubPacket(runtime, *closeShopUpdate);
    bahamut::map::MapRuntimeResult finishResult =
        ProcessClientSubPacket(runtime, *finishUpdate);
    const bahamut::map::MapSession* completedSession =
        runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(beginResult.Succeeded(), "MapRuntime shop buy-cancel bridge should prime session");
    BAHAMUT_REQUIRE(startResult.Succeeded(), "MapRuntime shop buy-cancel bridge should process EventStart");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(startResult, "welcomeTalk"), "MapRuntime shop buy-cancel bridge should send welcomeTalk");
    BAHAMUT_REQUIRE(welcomeResult.Succeeded(), "MapRuntime shop buy-cancel bridge should resume welcomeTalk");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(welcomeResult, "selectMode"), "MapRuntime shop buy-cancel bridge should send selectMode");
    BAHAMUT_REQUIRE(selectModeResult.Succeeded(), "MapRuntime shop buy-cancel bridge should resume selectMode");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(selectModeResult, "openShopBuy"), "MapRuntime shop buy-cancel bridge should send openShopBuy");
    BAHAMUT_REQUIRE(openShopResult.Succeeded(), "MapRuntime shop buy-cancel bridge should resume openShopBuy");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(openShopResult, "selectShopBuy"), "MapRuntime shop buy-cancel bridge should send selectShopBuy");
    BAHAMUT_REQUIRE(selectShopResult.Succeeded(), "MapRuntime shop buy-cancel bridge should resume selectShopBuy cancel");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(selectShopResult, "closeShopBuy"), "MapRuntime shop buy-cancel bridge should send closeShopBuy");
    BAHAMUT_REQUIRE(closeShopResult.Succeeded(), "MapRuntime shop buy-cancel bridge should resume closeShopBuy");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(closeShopResult, "finishTalkTurn"), "MapRuntime shop buy-cancel bridge should send finishTalkTurn");
    BAHAMUT_REQUIRE(finishResult.Succeeded(), "MapRuntime shop buy-cancel bridge should finish event");
    BAHAMUT_REQUIRE(ContainsOpcode(finishResult, bahamut::protocol::MapServerOpcode::EndEvent), "MapRuntime shop buy-cancel bridge should send EndEvent");
    BAHAMUT_REQUIRE((completedSession != nullptr && !completedSession->eventCoroutineWait.has_value()), "MapRuntime shop buy-cancel bridge should clear event coroutine");
}

TEST_CASE("Map runtime bridges a Populace shop salesman purchase", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                                       actorId        = bahamut::map::MakeNpcActorId(23001, 9);
    bahamut::map::MapSession                                  fixtureSession = MakeShopSalesmanSession(100, false);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::lua::LuaHost                                     host(ShopSalesmanScriptsRoot());
    // sellPrice (999) is deliberately unrelated to the shop item's price
    // (25): a regression to reading sellPrice for the buy price would charge
    // 999*2 gil instead of 25*2, failing the currency assertions below.
    const std::vector<bahamut::map::MapLuaItemEntry> items = {
        { 2027101, "test buy item", "weapon", 99, 999, false, false }
    };
    sol::state_view stockState(host.RawState());
    REQUIRE(stockState.safe_script(
                          "package.loaded['data/shops'] = { [5001] = { [2027101] = { itemId = 2027101, itemQuality = 1, price = 25 } } }",
                          sol::script_pass_on_error)
                .valid());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        {},
        { MakeShopSalesmanActor(actorId) },
        items,
        {},
        {},
        {});
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> packets = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail())
    };
    BAHAMUT_REQUIRE(std::all_of(packets.begin(), packets.end(), [](const std::optional<bahamut::protocol::SubPacket>& packet)
                                {
                                    return packet.has_value();
                                }),
                    "MapRuntime shop purchase setup packets should build");

    for (const std::optional<bahamut::protocol::SubPacket>& packet : packets)
    {
        bahamut::map::MapRuntimeResult setupResult =
            ProcessClientSubPacket(runtime, *packet);
        BAHAMUT_REQUIRE(setupResult.Succeeded(), "MapRuntime shop purchase setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> purchaseUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 1, 2 }));
    BAHAMUT_REQUIRE(purchaseUpdate.has_value(), "MapRuntime shop purchase update packet should build");

    bahamut::map::MapRuntimeResult purchaseResult =
        ProcessClientSubPacket(runtime, *purchaseUpdate);
    std::optional<bahamut::protocol::SubPacket> closeUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNumberTail({ 0, 0 }));
    std::optional<bahamut::protocol::SubPacket> closeShopUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaNilTail());
    std::optional<bahamut::protocol::SubPacket> finishUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x417, 0x517, 0x617, 3, LuaNilTail());
    if (closeUpdate.has_value() && closeShopUpdate.has_value() && finishUpdate.has_value())
    {
        static_cast<void>(ProcessClientSubPacket(runtime, *closeUpdate));
        static_cast<void>(ProcessClientSubPacket(runtime, *closeShopUpdate));
        static_cast<void>(ProcessClientSubPacket(runtime, *finishUpdate));
    }

    const std::vector<RecordedInventoryOperation> operations =
        RecordedInventoryOperations(characterInterface.db, { &(*fixtureSession.character) });

    BAHAMUT_REQUIRE(purchaseResult.Succeeded(), "MapRuntime shop purchase bridge should process selected item");
    BAHAMUT_REQUIRE(operations.size() == 2, "MapRuntime shop purchase bridge should persist gil debit and item add");
    BAHAMUT_REQUIRE(operations[0].kind == bahamut::map::ItemChangeKind::UpdateItemQuantity, "MapRuntime shop purchase bridge should persist gil quantity update first");
    BAHAMUT_REQUIRE(operations[0].packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals, "MapRuntime shop purchase bridge should update currency package");
    BAHAMUT_REQUIRE((operations[0].item.itemId == 1000001 && operations[0].item.quantity == 50), "MapRuntime shop purchase bridge should persist remaining gil");
    BAHAMUT_REQUIRE(operations[1].kind == bahamut::map::ItemChangeKind::AddItem, "MapRuntime shop purchase bridge should persist item add after the debit");
    BAHAMUT_REQUIRE(operations[1].packageId == bahamut::map::kCharacterItemPackageNormal, "MapRuntime shop purchase bridge should add to normal package");
    BAHAMUT_REQUIRE((operations[1].item.itemId == 2027101 && operations[1].item.quantity == 2), "MapRuntime shop purchase bridge should add selected item quantity");
    BAHAMUT_REQUIRE(ContainsOpcode(purchaseResult, bahamut::protocol::MapServerOpcode::InventoryBeginChange), "MapRuntime shop purchase bridge should emit inventory change begin");
    BAHAMUT_REQUIRE(ContainsGameMessageWithActorTextId(purchaseResult, 25061), "MapRuntime shop purchase bridge should emit purchase success message");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(purchaseResult, "selectShopBuy"), "MapRuntime shop purchase bridge should return to selectShopBuy");
}

TEST_CASE("Shop salesman buy rejects a zero quantity", "[map][map-lua-runtime-shop-bridge]")
{
    bahamut::map::MapSession                                  fixtureSession = MakeShopSalesmanSession(100, false);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::map::MapRuntimeResult                            purchaseResult;
    {
        RunShopSalesmanBuySelect(LuaNumberTail({ 1, 0 }), purchaseResult);
    }

    BAHAMUT_REQUIRE(purchaseResult.Succeeded(), "zero-quantity buy should process without error");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*fixtureSession.character) }).empty(), "zero-quantity buy should not add the item or charge currency");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(purchaseResult, "finishTalkTurn"), "zero-quantity buy should abort via finishTalkTurn instead of purchasing");
}

TEST_CASE("Shop salesman buy rejects a negative quantity", "[map][map-lua-runtime-shop-bridge]")
{
    bahamut::map::MapSession                                  fixtureSession = MakeShopSalesmanSession(100, false);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::map::MapRuntimeResult                            purchaseResult;
    {
        RunShopSalesmanBuySelect(LuaNumberTail({ 1, -1 }), purchaseResult);
    }

    BAHAMUT_REQUIRE(purchaseResult.Succeeded(), "negative-quantity buy should process without error");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*fixtureSession.character) }).empty(), "negative-quantity buy should not mint currency via a negative total");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(purchaseResult, "finishTalkTurn"), "negative-quantity buy should abort via finishTalkTurn instead of purchasing");
}

TEST_CASE("Shop salesman buy rejects an oversized quantity", "[map][map-lua-runtime-shop-bridge]")
{
    bahamut::map::MapSession                                  fixtureSession = MakeShopSalesmanSession(100, false);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::map::MapRuntimeResult                            purchaseResult;
    // price 67 * 100000000 = 6700000000, decisively over the unsigned 32-bit
    // currency ceiling (4294967295).
    {
        RunShopSalesmanBuySelect(LuaNumberTail({ 1, 100000000 }), purchaseResult);
    }

    BAHAMUT_REQUIRE(purchaseResult.Succeeded(), "oversized-quantity buy should process without error");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*fixtureSession.character) }).empty(), "oversized-quantity buy should not overflow the unsigned 32-bit currency total");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(purchaseResult, "finishTalkTurn"), "oversized-quantity buy should abort via finishTalkTurn instead of purchasing");
}

TEST_CASE("Shop salesman buy rejects a fractional quantity", "[map][map-lua-runtime-shop-bridge]")
{
    // The client->server wire tail only encodes int32 numbers (LuaNumberTail
    // below), so a fractional quantity cannot be built as a packet; drive
    // the coroutine directly to inject a non-integer selectShopBuy return.
    //
    // Drive the PRODUCTION script (scripts/actor_templates/populace/shop/
    // PopulaceShopSalesman.lua) so a guard deleted from production, not just
    // the fixture copy, fails this test. Actor class id 1600011 and shop row
    // 1001001 mirror the PopulaceShopSalesman.lua shopInfo table and sql/shop_items.sql
    // (Maiden Carp, price 67, sql/item.sql row 3011106).
    const std::uint32_t                                       actorId = bahamut::map::MakeNpcActorId(23001, 9);
    bahamut::map::MapSession                                  session = MakeShopSalesmanSession(100, false);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    const std::vector<bahamut::map::MapLuaItemEntry>          items = {
        { 3011106, "Maiden Carp", "Normal/FoodItem", 99, 14, false, false }
    };
    sol::state_view stockState(host.RawState());
    REQUIRE(stockState.safe_script(
                          "package.loaded['data/shops'] = { [1001] = { [1001001] = { itemId = 3011106, itemQuality = 1, price = 67 } } }",
                          sol::script_pass_on_error)
                .valid());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        {},
        { MakeProductionShopSalesmanActor(actorId) },
        items,
        {},
        {},
        {});

    const bahamut::map::MapLuaStaticActorEntry shopActor = MakeProductionShopSalesmanActor(actorId);

    bahamut::map::MapLuaRuntimeStatus welcome =
        runtime.CallActorHook(session, 23001, "sea0Field01", shopActor, "onEventStarted");
    BAHAMUT_REQUIRE((welcome.Succeeded() && welcome.eventCoroutineId != 0), "fractional-quantity buy setup should pause on welcomeTalk");

    const std::vector<bahamut::map::MapLuaRuntimeActionArgument> noArguments;
    bahamut::map::MapLuaRuntimeStatus                            selectMode =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", welcome.eventCoroutineId, noArguments);
    BAHAMUT_REQUIRE((selectMode.Succeeded() && selectMode.eventCoroutineId != 0), "fractional-quantity buy setup should pause on selectMode");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> chooseBuyMode = {
        LuaRuntimeNumber(1.0)
    };
    bahamut::map::MapLuaRuntimeStatus openShop =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", selectMode.eventCoroutineId, chooseBuyMode);
    BAHAMUT_REQUIRE((openShop.Succeeded() && openShop.eventCoroutineId != 0), "fractional-quantity buy setup should pause on openShopBuy");

    bahamut::map::MapLuaRuntimeStatus selectShop =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", openShop.eventCoroutineId, noArguments);
    BAHAMUT_REQUIRE((selectShop.Succeeded() && selectShop.eventCoroutineId != 0), "fractional-quantity buy setup should pause on selectShopBuy");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 2> fractionalQuantity = {
        LuaRuntimeNumber(1.0),
        LuaRuntimeNumber(1.5)
    };
    bahamut::map::MapLuaRuntimeStatus purchase =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", selectShop.eventCoroutineId, fractionalQuantity);

    bool sentFinishTalkTurn = false;
    for (const bahamut::map::MapLuaRuntimeAction& action : purchase.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction &&
            action.eventFunctionName == "finishTalkTurn")
        {
            sentFinishTalkTurn = true;
        }
    }

    BAHAMUT_REQUIRE(purchase.Succeeded(), "fractional-quantity buy should process without a Lua error");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*session.character) }).empty(), "fractional-quantity buy should not add the item or charge currency");
    BAHAMUT_REQUIRE(sentFinishTalkTurn, "fractional-quantity buy should abort via finishTalkTurn instead of purchasing");
}

TEST_CASE("Shop salesman buy attempts a purchase at the maximum unsigned total", "[map][map-lua-runtime-shop-bridge]")
{
    // Pin the guard's inclusive upper bound: entry.price * buyCount <=
    // 4294967295 (not <). A purpose-built price-1 item lets quantity ==
    // 4294967295 land exactly on the ceiling instead of past it.
    const std::uint32_t      actorId = bahamut::map::MakeNpcActorId(23001, 9);
    bahamut::map::MapSession session = MakeShopSalesmanSession(100, false);
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*session.character);
    bahamut::lua::LuaHost                            host(ShopSalesmanScriptsRoot());
    const std::vector<bahamut::map::MapLuaItemEntry> items = {
        { 2027101, "test buy item", "weapon", 99, 999, false, false }
    };
    sol::state_view stockState(host.RawState());
    REQUIRE(stockState.safe_script(
                          "package.loaded['data/shops'] = { [5001] = { [2027101] = { itemId = 2027101, itemQuality = 1, price = 1 } } }",
                          sol::script_pass_on_error)
                .valid());
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        {},
        { MakeShopSalesmanActor(actorId) },
        items,
        {},
        {},
        {});

    const bahamut::map::MapLuaStaticActorEntry shopActor = MakeShopSalesmanActor(actorId);

    bahamut::map::MapLuaRuntimeStatus welcome =
        runtime.CallActorHook(session, 23001, "sea0Field01", shopActor, "onEventStarted");
    BAHAMUT_REQUIRE((welcome.Succeeded() && welcome.eventCoroutineId != 0), "max-total buy setup should pause on welcomeTalk");

    const std::vector<bahamut::map::MapLuaRuntimeActionArgument> noArguments;
    bahamut::map::MapLuaRuntimeStatus                            selectMode =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", welcome.eventCoroutineId, noArguments);
    BAHAMUT_REQUIRE((selectMode.Succeeded() && selectMode.eventCoroutineId != 0), "max-total buy setup should pause on selectMode");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 1> chooseBuyMode = {
        LuaRuntimeNumber(1.0)
    };
    bahamut::map::MapLuaRuntimeStatus openShop =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", selectMode.eventCoroutineId, chooseBuyMode);
    BAHAMUT_REQUIRE((openShop.Succeeded() && openShop.eventCoroutineId != 0), "max-total buy setup should pause on openShopBuy");

    bahamut::map::MapLuaRuntimeStatus selectShop =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", openShop.eventCoroutineId, noArguments);
    BAHAMUT_REQUIRE((selectShop.Succeeded() && selectShop.eventCoroutineId != 0), "max-total buy setup should pause on selectShopBuy");

    const std::array<bahamut::map::MapLuaRuntimeActionArgument, 2> maxTotalQuantity = {
        LuaRuntimeNumber(1.0),
        LuaRuntimeNumber(4294967295.0)
    };
    bahamut::map::MapLuaRuntimeStatus purchase =
        runtime.ResumeEventCoroutine(session, 23001, "sea0Field01", selectShop.eventCoroutineId, maxTotalQuantity);

    bool sentFinishTalkTurn = false;
    for (const bahamut::map::MapLuaRuntimeAction& action : purchase.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction &&
            action.eventFunctionName == "finishTalkTurn")
        {
            sentFinishTalkTurn = true;
        }
    }

    BAHAMUT_REQUIRE(purchase.Succeeded(), "max-total buy should process without a Lua error");
    BAHAMUT_REQUIRE(!sentFinishTalkTurn, "a total exactly at the unsigned 32-bit ceiling should be attempted, "
                                         "not rejected by the guard's finishTalkTurn abort path");
}

TEST_CASE("Map runtime bridges a Populace shop salesman sell", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                                       actorId        = bahamut::map::MakeNpcActorId(23001, 9);
    bahamut::map::MapSession                                  fixtureSession = MakeShopSalesmanSession(0, true);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::lua::LuaHost                                     host(ShopSalesmanScriptsRoot());
    const std::vector<bahamut::map::MapLuaItemEntry>          items = {
        { 8040001, "practice sword", "weapon", 99, 10, false, false }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        {},
        { MakeShopSalesmanActor(actorId) },
        items);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> packets = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 2 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 1, 2, 1, 0, 1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNilTail())
    };
    BAHAMUT_REQUIRE(std::all_of(packets.begin(), packets.end(), [](const std::optional<bahamut::protocol::SubPacket>& packet)
                                {
                                    return packet.has_value();
                                }),
                    "MapRuntime shop sell setup packets should build");

    for (const std::optional<bahamut::protocol::SubPacket>& packet : packets)
    {
        bahamut::map::MapRuntimeResult setupResult =
            ProcessClientSubPacket(runtime, *packet);
        BAHAMUT_REQUIRE(setupResult.Succeeded(), "MapRuntime shop sell setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> sellUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaSellConfirmTail());
    BAHAMUT_REQUIRE(sellUpdate.has_value(), "MapRuntime shop sell update packet should build");

    bahamut::map::MapRuntimeResult sellResult =
        ProcessClientSubPacket(runtime, *sellUpdate);
    std::optional<bahamut::protocol::SubPacket> closeUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x417, 0x517, 0x617, 3, LuaNilTail());
    std::optional<bahamut::protocol::SubPacket> closeShopUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x418, 0x518, 0x618, 3, LuaNilTail());
    std::optional<bahamut::protocol::SubPacket> finishUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x419, 0x519, 0x619, 3, LuaNilTail());
    if (closeUpdate.has_value() && closeShopUpdate.has_value() && finishUpdate.has_value())
    {
        static_cast<void>(ProcessClientSubPacket(runtime, *closeUpdate));
        static_cast<void>(ProcessClientSubPacket(runtime, *closeShopUpdate));
        static_cast<void>(ProcessClientSubPacket(runtime, *finishUpdate));
    }

    const std::vector<RecordedInventoryOperation> operations =
        RecordedInventoryOperations(characterInterface.db, { &(*fixtureSession.character) });

    BAHAMUT_REQUIRE(sellResult.Succeeded(), "MapRuntime shop sell bridge should process selected item");
    BAHAMUT_REQUIRE(operations.size() == 2, "MapRuntime shop sell bridge should persist slot removal and currency add");
    BAHAMUT_REQUIRE(operations[0].kind == bahamut::map::ItemChangeKind::RemoveItem, "MapRuntime shop sell bridge should persist normal slot removal first");
    BAHAMUT_REQUIRE(operations[0].packageId == bahamut::map::kCharacterItemPackageNormal, "MapRuntime shop sell bridge should remove from normal package");
    BAHAMUT_REQUIRE((operations[0].slot == 0 && operations[0].item.quantity == 2), "MapRuntime shop sell bridge should remove selected quantity from slot");
    BAHAMUT_REQUIRE(operations[1].kind == bahamut::map::ItemChangeKind::AddItem, "MapRuntime shop sell bridge should persist currency add after removal");
    BAHAMUT_REQUIRE(operations[1].packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals, "MapRuntime shop sell bridge should add currency");
    BAHAMUT_REQUIRE((operations[1].item.itemId == 1000001 && operations[1].item.quantity == 20), "MapRuntime shop sell bridge should add sale payout");
    BAHAMUT_REQUIRE(ContainsGameMessageWithActorTextId(sellResult, 25075), "MapRuntime shop sell bridge should emit sale success message");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(sellResult, "selectShopSell"), "MapRuntime shop sell bridge should return to selectShopSell");
}

TEST_CASE("Shop salesman sell clamps an over-inflated quantity", "[map][map-lua-runtime-shop-bridge]")
{
    bahamut::map::MapSession                                  fixtureSession = MakeShopSalesmanSession(0, true);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::map::MapRuntimeResult                            sellResult;
    {
        RunShopSalesmanSellConfirm(LuaSellConfirmTailWith(99, 1), sellResult);
    }

    const std::vector<RecordedInventoryOperation> operations =
        RecordedInventoryOperations(characterInterface.db, { &(*fixtureSession.character) });

    BAHAMUT_REQUIRE(sellResult.Succeeded(), "overpay sell should process");
    BAHAMUT_REQUIRE(operations.size() == 2, "overpay sell should persist exactly the clamped removal and payout");
    BAHAMUT_REQUIRE(operations[0].kind == bahamut::map::ItemChangeKind::RemoveItem, "overpay sell should remove the slot first");
    BAHAMUT_REQUIRE(operations[0].item.quantity == 2, "overpay sell should remove only the real stack quantity");
    BAHAMUT_REQUIRE(operations[1].kind == bahamut::map::ItemChangeKind::AddItem, "overpay sell should credit currency after removal");
    BAHAMUT_REQUIRE(operations[1].item.quantity == 20, "overpay sell should pay the clamped 2 x 10, not the claimed 99 x 10");
}

TEST_CASE("Shop salesman sell rejects an out-of-range slot", "[map][map-lua-runtime-shop-bridge]")
{
    bahamut::map::MapSession                                  fixtureSession = MakeShopSalesmanSession(0, true);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::map::MapRuntimeResult                            sellResult;
    {
        RunShopSalesmanSellConfirm(LuaSellConfirmTailWith(2, 99), sellResult);
    }

    BAHAMUT_REQUIRE(sellResult.Succeeded(), "out-of-range sell should process without error");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*fixtureSession.character) }).empty(), "out-of-range sell should neither remove an item nor credit currency");
}

TEST_CASE("Shop salesman sell inform rejects an empty slot", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                                       actorId        = bahamut::map::MakeNpcActorId(23001, 9);
    bahamut::map::MapSession                                  fixtureSession = MakeShopSalesmanSession(0, false);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::lua::LuaHost                                     host(ShopSalesmanScriptsRoot());
    const std::vector<bahamut::map::MapLuaItemEntry>          items = {
        { 8040001, "practice sword", "weapon", 99, 10, false, false }
    };
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host, {}, { MakeShopSalesmanActor(actorId) }, items);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> setupPackets = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 2 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail())
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : setupPackets)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "inform-empty setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "inform-empty setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> informUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 1, 2, 1, 0, 1 }));
    BAHAMUT_REQUIRE(informUpdate.has_value(), "inform-empty packet should build");
    bahamut::map::MapRuntimeResult informResult =
        ProcessClientSubPacket(runtime, *informUpdate);

    BAHAMUT_REQUIRE(informResult.Succeeded(), "inform against an empty slot should not error the hook");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*fixtureSession.character) }).empty(), "inform against an empty slot should persist nothing");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(informResult, "finishTalkTurn"), "inform against an empty slot should abort cleanly via finishTalkTurn");
}

TEST_CASE("Populace local data is isolated across templates", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t      actorId = bahamut::map::MakeNpcActorId(23001, 7);
    bahamut::map::MapSession session = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*session.character);
    bahamut::lua::LuaHost           host(CollideScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host, {}, { MakeCollideAlphaActor(actorId) });
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    bahamut::ipc::SessionBegin                  begin{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "collide isolation packets should build");

    static_cast<void>(runtime.ProcessSessionBegin(begin));
    bahamut::map::MapRuntimeResult startResult =
        ProcessClientSubPacket(runtime, *eventStart);

    std::optional<double> localOwn    = host.GetGlobalNumber("SYNTH_LOCAL_OWN");
    std::optional<double> localOther  = host.GetGlobalNumber("SYNTH_LOCAL_OTHER");
    std::optional<double> globalOwn   = host.GetGlobalNumber("SYNTH_GLOBAL_OWN");
    std::optional<double> globalOther = host.GetGlobalNumber("SYNTH_GLOBAL_OTHER");

    BAHAMUT_REQUIRE(startResult.Succeeded(), "collide isolation event should process");
    BAHAMUT_REQUIRE((localOwn.has_value() && *localOwn == 1.0), "a local data table keeps this template's own entry");
    BAHAMUT_REQUIRE((localOther.has_value() && *localOther == 0.0), "a local data table does not see the sibling template's entry");
    BAHAMUT_REQUIRE((globalOwn.has_value() && *globalOwn == 0.0), "a global data table loses its own entry to the later-loaded sibling");
    BAHAMUT_REQUIRE((globalOther.has_value() && *globalOther == 1.0), "a global data table resolves to the sibling's entry (the collision the fix prevents)");
}

TEST_CASE("Production shop Populace templates load into the actor template cache", "[map][map-lua-runtime-shop-bridge]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    BAHAMUT_REQUIRE(host.ResolveFunctionFromActorTemplate("actor_templates/populace/PopulaceBlackMarketeer", "init").valid(), "PopulaceBlackMarketeer should still cache after localizing shopInfo");
    BAHAMUT_REQUIRE(host.ResolveFunctionFromActorTemplate("actor_templates/populace/PopulaceCompanyShop", "init").valid(), "PopulaceCompanyShop should still cache after localizing gcOfficer/shopInfo");
    BAHAMUT_REQUIRE(host.ResolveFunctionFromActorTemplate("actor_templates/populace/PopulaceCompanyOfficer", "init").valid(), "PopulaceCompanyOfficer should still cache after localizing gcOfficer");
    BAHAMUT_REQUIRE(host.ResolveFunctionFromActorTemplate("actor_templates/populace/PopulaceCompanyGLPublisher", "init").valid(), "PopulaceCompanyGLPublisher should still cache after localizing gcOfficer");
    BAHAMUT_REQUIRE(host.ResolveFunctionFromActorTemplate("actor_templates/populace/shop/PopulaceShopSalesman", "init").valid(), "PopulaceShopSalesman should still cache after localizing shopInfo/shopRange");
    BAHAMUT_REQUIRE(host.ResolveFunctionFromActorTemplate("actor_templates/populace/PopulaceCompanyWarp", "init").valid(), "PopulaceCompanyWarp should still cache after localizing warpNpc/aethernet");
    BAHAMUT_REQUIRE(host.ResolveFunctionFromActorTemplate("actor_templates/populace/shop/PopulaceGuildShop", "init").valid(), "PopulaceGuildShop should still cache after localizing guildShopInfo");
}

TEST_CASE("Cold zone Populace event runs the base template", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                        actorId = bahamut::map::MakeNpcActorId(23001, 7);
    bahamut::lua::LuaHost                      host(ProjectScriptsRoot());
    const bahamut::map::MapLuaStaticActorEntry actor =
        MakeBlackMarketeerActor(actorId);
    bahamut::map::LuaHostMapRuntime runtime(host, {}, { actor });

    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallActorHook(
            MakeSession(), 23001, "sea0Field01", actor, "onEventStarted");

    BAHAMUT_REQUIRE(status.executed, "cold-zone BlackMarketeer onEventStarted should execute");
    BAHAMUT_REQUIRE(status.scriptPath == "actor_templates/populace/PopulaceBlackMarketeer", "cold-zone BlackMarketeer should report its base template path");
    BAHAMUT_REQUIRE((!status.runtimeActions.empty() && status.runtimeActions[0].kind == bahamut::map::MapLuaRuntimeActionKind::RunEventFunction), "cold-zone BlackMarketeer should record a client event function");
    BAHAMUT_REQUIRE((!status.runtimeActions.empty() && status.runtimeActions[0].eventFunctionName == "eventTalkWelcome"), "cold-zone BlackMarketeer should run its own eventTalkWelcome, not a "
                                                                                                                          "zone sibling's onEventStarted");

    if (status.eventCoroutineId != 0)
    {
        static_cast<void>(host.ReleaseCoroutine(status.eventCoroutineId));
    }
}

TEST_CASE("Black Marketeer gil shop charges the gil price", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                                       actorId = bahamut::map::MakeNpcActorId(23001, 7);
    bahamut::map::MapSession                                  session = MakeGcShopSession(0, 15000, 0);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime                           luaRuntime(
        host, {}, { MakeBlackMarketeerActor(actorId) });
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> setup = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : setup)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "gil shop setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "gil shop setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> buyUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNumberTail({ 0, 1001 }));
    BAHAMUT_REQUIRE(buyUpdate.has_value(), "gil shop buy packet should build");
    bahamut::map::MapRuntimeResult buyResult =
        ProcessClientSubPacket(runtime, *buyUpdate);

    const std::vector<std::optional<bahamut::protocol::SubPacket>> teardown = {
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 0, 0 })),
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x417, 0x517, 0x617, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : teardown)
    {
        if (packet.has_value())
        {
            static_cast<void>(ProcessClientSubPacket(runtime, *packet));
        }
    }

    const std::vector<RecordedInventoryOperation> operations =
        RecordedInventoryOperations(characterInterface.db, { &(*session.character) });

    BAHAMUT_REQUIRE(buyResult.Succeeded(), "gil shop purchase should process");
    BAHAMUT_REQUIRE(operations.size() == 2, "gil shop purchase should persist gil debit + item add");
    BAHAMUT_REQUIRE((operations[0].kind == bahamut::map::ItemChangeKind::UpdateItemQuantity && operations[0].packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals && operations[0].item.itemId == 1000001 && operations[0].item.quantity == 5000), "gil shop should charge gilPrice 10000 (column [2]), leaving 5000");
    BAHAMUT_REQUIRE((operations[1].kind == bahamut::map::ItemChangeKind::AddItem && operations[1].packageId == bahamut::map::kCharacterItemPackageNormal && operations[1].item.itemId == 3020202 && operations[1].item.quantity == 1), "gil shop should add the purchased item");
    BAHAMUT_REQUIRE(ContainsGameMessageWithActorTextId(buyResult, 25061), "gil shop should emit the gil purchase message");
}

TEST_CASE("Black Marketeer seal shop charges the seal price", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                                       actorId = bahamut::map::MakeNpcActorId(23001, 7);
    bahamut::map::MapSession                                  session = MakeGcShopSession(1, 0, 150);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime                           luaRuntime(
        host, {}, { MakeBlackMarketeerActor(actorId) });
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> setup = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 2 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : setup)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "seal shop setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "seal shop setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> buyUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 0, 1001 }));
    BAHAMUT_REQUIRE(buyUpdate.has_value(), "seal shop buy packet should build");
    bahamut::map::MapRuntimeResult buyResult =
        ProcessClientSubPacket(runtime, *buyUpdate);

    const std::vector<std::optional<bahamut::protocol::SubPacket>> teardown = {
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNumberTail({ 0, 0 })),
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x417, 0x517, 0x617, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x418, 0x518, 0x618, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : teardown)
    {
        if (packet.has_value())
        {
            static_cast<void>(ProcessClientSubPacket(runtime, *packet));
        }
    }

    const std::vector<RecordedInventoryOperation> operations =
        RecordedInventoryOperations(characterInterface.db, { &(*session.character) });

    BAHAMUT_REQUIRE(buyResult.Succeeded(), "seal shop purchase should process");
    BAHAMUT_REQUIRE(operations.size() == 2, "seal shop purchase should persist seal debit + item add");
    BAHAMUT_REQUIRE((operations[0].kind == bahamut::map::ItemChangeKind::UpdateItemQuantity && operations[0].packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals && operations[0].item.itemId == 1000201 && operations[0].item.quantity == 50), "seal shop should charge sealPrice 100 (column [3]), leaving 50");
    BAHAMUT_REQUIRE((operations[1].kind == bahamut::map::ItemChangeKind::AddItem && operations[1].item.itemId == 3020202 && operations[1].item.quantity == 1), "seal shop should add the purchased item");
    BAHAMUT_REQUIRE(ContainsGameMessageWithActorTextId(buyResult, 25275), "seal shop should emit the GC-seal exchange message");
}

TEST_CASE("Black Marketeer refuses a held aetherpass without a charge", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                actorId = bahamut::map::MakeNpcActorId(23001, 7);
    bahamut::map::MapSession           session = MakeGcShopSession(0, 500000, 0);
    bahamut::map::CharacterItemPackage keyItems;
    keyItems.packageId = bahamut::map::kCharacterItemPackageKeyItems;
    keyItems.items.push_back(MakeInventoryItem(0x600002, 2001014, 1));
    session.character->itemPackages.push_back(std::move(keyItems));
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime                           luaRuntime(
        host, {}, { MakeBlackMarketeerActor(actorId) });
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> setup = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : setup)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "gil shop setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "gil shop setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> buyUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNumberTail({ 0, 1301 }));
    BAHAMUT_REQUIRE(buyUpdate.has_value(), "gil shop buy packet should build");
    bahamut::map::MapRuntimeResult buyResult =
        ProcessClientSubPacket(runtime, *buyUpdate);

    const std::vector<std::optional<bahamut::protocol::SubPacket>> teardown = {
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 0, 0 })),
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x417, 0x517, 0x617, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : teardown)
    {
        if (packet.has_value())
        {
            static_cast<void>(ProcessClientSubPacket(runtime, *packet));
        }
    }

    const std::vector<RecordedInventoryOperation> operations =
        RecordedInventoryOperations(characterInterface.db, { &(*session.character) });

    BAHAMUT_REQUIRE(buyResult.Succeeded(), "refused purchase should process");
    BAHAMUT_REQUIRE(operations.empty(), "a held aetherpass must cost nothing");
    BAHAMUT_REQUIRE(ContainsGameMessageWithActorTextId(buyResult, 40279), "shop should say the item is already held");
}

TEST_CASE("Black Marketeer rejects another city index", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                                       actorId = bahamut::map::MakeNpcActorId(23001, 7);
    bahamut::map::MapSession                                  session = MakeGcShopSession(0, 150, 0);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime                           luaRuntime(
        host, {}, { MakeBlackMarketeerActor(actorId) });
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> setup = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : setup)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "cross-city guard setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "cross-city guard setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> guardUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNumberTail({ 0, 2001 }));
    BAHAMUT_REQUIRE(guardUpdate.has_value(), "cross-city guard buy packet should build");
    bahamut::map::MapRuntimeResult guardResult =
        ProcessClientSubPacket(runtime, *guardUpdate);

    const std::optional<bahamut::protocol::SubPacket> closeUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNilTail());
    BAHAMUT_REQUIRE(closeUpdate.has_value(), "cross-city close reply packet should build");
    const bahamut::map::MapRuntimeResult closeResult = ProcessClientSubPacket(runtime, *closeUpdate);

    BAHAMUT_REQUIRE(guardResult.Succeeded(), "cross-city marketeer index should process");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(guardResult, "eventGilShopMenuClose"), "cross-city index should close the shop");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(closeResult, "eventTalkBye"), "the close reply should reach the farewell");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*session.character) }).empty(), "cross-city index must not purchase another city's stock");
}

TEST_CASE("Concurrent seal shops use per-player currency", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t         actorId = bahamut::map::MakeNpcActorId(23001, 7);
    bahamut::map::CharacterCore charA   = *MakeGcShopSession(1, 0, 15000).character;
    bahamut::map::CharacterCore charB   = *MakeGcShopSession(2, 0, 15000).character;
    charB.id                            = 0x200;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(charA);
    characterInterface.db.AddCharacter(charB);
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(
        host, {}, { MakeBlackMarketeerActor(actorId) });
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> playerA = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 2 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail()),
    };

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x200, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> playerB = {
        BuildEventStartPacket(0x200, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
    };

    for (const std::optional<bahamut::protocol::SubPacket>& packet : playerA)
    {
        BAHAMUT_REQUIRE((packet.has_value() && ProcessClientSubPacket(runtime, *packet).Succeeded()), "player A seal setup packet should process");
    }
    for (const std::optional<bahamut::protocol::SubPacket>& packet : playerB)
    {
        BAHAMUT_REQUIRE((packet.has_value() && ProcessClientSubPacket(runtime, *packet).Succeeded()), "player B seal setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> buyUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 0, 1001 }));
    BAHAMUT_REQUIRE(buyUpdate.has_value(), "player A seal buy packet should build");
    bahamut::map::MapRuntimeResult buyResult = ProcessClientSubPacket(runtime, *buyUpdate);

    const std::vector<RecordedInventoryOperation> operations =
        RecordedInventoryOperations(characterInterface.db, { &charA, &charB });

    std::size_t playerAChanges = 0;
    bool        chargedOwnSeal = false;
    for (std::size_t index = 0; index < operations.size(); ++index)
    {
        if (operations[index].characterId != 0x100)
        {
            continue;
        }

        ++playerAChanges;
        const RecordedInventoryOperation& operation = operations[index];
        if (operation.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals && operation.item.itemId == 1000201)
        {
            chargedOwnSeal = true;
        }
    }

    BAHAMUT_REQUIRE(buyResult.Succeeded(), "concurrent seal buy should process");
    BAHAMUT_REQUIRE(playerAChanges >= 2, "player A should complete its own purchase, not be rejected by a leaked currency");
    BAHAMUT_REQUIRE(chargedOwnSeal, "player A should be charged its own GC seal currency, not player B's");
}

TEST_CASE("Company shop rejects an insufficient GC rank", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t      actorId = bahamut::map::MakeNpcActorId(23001, 8);
    bahamut::map::MapSession session = MakeGcShopSession(1, 0, 1000);
    session.character->gcRankLimsa   = 10;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime                           luaRuntime(
        host,
        {},
        { MakeCompanyShopActor(actorId) },
        {},
        {},
        {},
        {});
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> setup = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : setup)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "company shop rank setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "company shop rank setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> guardUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 0, 101022 }));
    BAHAMUT_REQUIRE(guardUpdate.has_value(), "company shop rank guard packet should build");
    bahamut::map::MapRuntimeResult guardResult =
        ProcessClientSubPacket(runtime, *guardUpdate);

    const std::vector<std::optional<bahamut::protocol::SubPacket>> teardown = {
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaNumberTail({ -1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x417, 0x517, 0x617, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : teardown)
    {
        if (packet.has_value())
        {
            static_cast<void>(ProcessClientSubPacket(runtime, *packet));
        }
    }

    BAHAMUT_REQUIRE(guardResult.Succeeded(), "company shop under-rank purchase should process");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(guardResult, "eventShopMenuClose"), "company shop should close on an under-rank index");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*session.character) }).empty(), "company shop under-rank purchase should not mutate item or seal inventory");
}

TEST_CASE("Company shop buys at the required GC rank", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t      actorId = bahamut::map::MakeNpcActorId(23001, 8);
    bahamut::map::MapSession session = MakeGcShopSession(1, 0, 1000);
    session.character->gcRankLimsa   = 11;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime                           luaRuntime(
        host,
        {},
        { MakeCompanyShopActor(actorId) },
        {},
        {},
        {},
        {});
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> setup = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : setup)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "company shop at-rank setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "company shop at-rank setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> buyUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 0, 101022 }));
    BAHAMUT_REQUIRE(buyUpdate.has_value(), "company shop at-rank buy packet should build");
    bahamut::map::MapRuntimeResult buyResult =
        ProcessClientSubPacket(runtime, *buyUpdate);

    const std::vector<std::optional<bahamut::protocol::SubPacket>> teardown = {
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNumberTail({ 0, -1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x417, 0x517, 0x617, 3, LuaNumberTail({ -1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x418, 0x518, 0x618, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : teardown)
    {
        if (packet.has_value())
        {
            static_cast<void>(ProcessClientSubPacket(runtime, *packet));
        }
    }

    const std::vector<RecordedInventoryOperation> operations =
        RecordedInventoryOperations(characterInterface.db, { &(*session.character) });

    BAHAMUT_REQUIRE(buyResult.Succeeded(), "company shop at-rank purchase should process");
    BAHAMUT_REQUIRE(operations.size() == 2, "company shop at-rank purchase should persist seal debit and item add");
    BAHAMUT_REQUIRE((operations[0].kind == bahamut::map::ItemChangeKind::RemoveItem && operations[0].packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals && operations[0].item.itemId == 1000201 && operations[0].item.quantity == 1000), "company shop at-rank purchase should remove the 1000-seal price");
    BAHAMUT_REQUIRE((operations[1].kind == bahamut::map::ItemChangeKind::AddItem && operations[1].packageId == bahamut::map::kCharacterItemPackageNormal && operations[1].item.itemId == 8013201 && operations[1].item.quantity == 1), "company shop at-rank purchase should add the rank-11 item");
    BAHAMUT_REQUIRE(ContainsGameMessageWithActorTextId(buyResult, 25275), "company shop at-rank purchase should emit the GC-seal exchange message");
}

TEST_CASE("Company shop rejects a cross GC index", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                                       actorId = bahamut::map::MakeNpcActorId(23001, 8);
    bahamut::map::MapSession                                  session = MakeGcShopSession(1, 0, 0);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime                           luaRuntime(
        host,
        {},
        { MakeCompanyShopActor(actorId) },
        {},
        {},
        {},
        {});
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> setup = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : setup)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "company shop setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "company shop setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> guardUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 0, 200003 }));
    BAHAMUT_REQUIRE(guardUpdate.has_value(), "company shop guard packet should build");
    bahamut::map::MapRuntimeResult guardResult =
        ProcessClientSubPacket(runtime, *guardUpdate);

    const std::vector<std::optional<bahamut::protocol::SubPacket>> teardown = {
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaNumberTail({ -1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x417, 0x517, 0x617, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : teardown)
    {
        if (packet.has_value())
        {
            static_cast<void>(ProcessClientSubPacket(runtime, *packet));
        }
    }

    BAHAMUT_REQUIRE(guardResult.Succeeded(), "company shop cross-GC index should process");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(guardResult, "eventShopMenuClose"), "company shop should close on a cross-GC index");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*session.character) }).empty(), "company shop should not purchase on a cross-GC index");
}

TEST_CASE("Company shop rejects an unknown index", "[map][map-lua-runtime-shop-bridge]")
{
    const std::uint32_t                                       actorId = bahamut::map::MakeNpcActorId(23001, 8);
    bahamut::map::MapSession                                  session = MakeGcShopSession(1, 0, 0);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*session.character);
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime                           luaRuntime(
        host,
        {},
        { MakeCompanyShopActor(actorId) },
        {},
        {},
        {},
        {});
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }));

    const std::vector<std::optional<bahamut::protocol::SubPacket>> setup = {
        BuildEventStartPacket(0x100, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F }),
        BuildEventUpdatePacket(0x100, actorId, 0x411, 0x511, 0x611, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x412, 0x512, 0x612, 3, LuaNumberTail({ 1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x413, 0x513, 0x613, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : setup)
    {
        BAHAMUT_REQUIRE(packet.has_value(), "unknown-index setup packet should build");
        BAHAMUT_REQUIRE(ProcessClientSubPacket(runtime, *packet).Succeeded(), "unknown-index setup packet should process");
    }

    std::optional<bahamut::protocol::SubPacket> guardUpdate =
        BuildEventUpdatePacket(0x100, actorId, 0x414, 0x514, 0x614, 3, LuaNumberTail({ 0, 199999 }));
    BAHAMUT_REQUIRE(guardUpdate.has_value(), "unknown-index guard packet should build");
    bahamut::map::MapRuntimeResult guardResult =
        ProcessClientSubPacket(runtime, *guardUpdate);

    const std::vector<std::optional<bahamut::protocol::SubPacket>> teardown = {
        BuildEventUpdatePacket(0x100, actorId, 0x415, 0x515, 0x615, 3, LuaNilTail()),
        BuildEventUpdatePacket(0x100, actorId, 0x416, 0x516, 0x616, 3, LuaNumberTail({ -1 })),
        BuildEventUpdatePacket(0x100, actorId, 0x417, 0x517, 0x617, 3, LuaNilTail()),
    };
    for (const std::optional<bahamut::protocol::SubPacket>& packet : teardown)
    {
        if (packet.has_value())
        {
            static_cast<void>(ProcessClientSubPacket(runtime, *packet));
        }
    }

    BAHAMUT_REQUIRE(guardResult.Succeeded(), "company shop unknown index should process without crashing");
    BAHAMUT_REQUIRE(ContainsRunEventFunction(guardResult, "eventShopMenuClose"), "company shop should close on an unknown index");
    BAHAMUT_REQUIRE(RecordedInventoryOperations(characterInterface.db, { &(*session.character) }).empty(), "company shop should not purchase on an unknown index");
}

// Frozen getter conversion, backed by the same source records.
static int LegacyStockLookup(lua_State* state)
{
    const int argumentIndex = lua_istable(state, 1) != 0 && lua_gettop(state) >= 2 ? 2 : 1;
    if (lua_isnumber(state, argumentIndex) == 0)
    {
        lua_pushnil(state);
        return 1;
    }
    const lua_Integer shopRowId = lua_tointeger(state, argumentIndex);
    lua_rawgeti(state, lua_upvalueindex(1), static_cast<int>(shopRowId));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }
    return 1;
}

static void InstallStockProbe(bahamut::map::LuaHostMapRuntime& runtime)
{
    static_cast<void>(runtime.CallActorHook(
        MakeSession(), 23001, "sea0Field01", MakeBlackMarketeerActor(bahamut::map::MakeNpcActorId(23001, 7)), "gcStockMissingHook"));
}

TEST_CASE("GC stock preserves getters and view ownership", "[map][lua][map-lua-runtime-shop-bridge]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(bahamut::map::ValidateGcSealShopStock(host).Succeeded());
    bahamut::map::LuaHostMapRuntime runtime(host);
    InstallStockProbe(runtime);
    lua_State*      raw = host.RawState();
    sol::state_view state(raw);
    REQUIRE(state["getGcSealShopItem"].get_type() == sol::type::function);
    const sol::object source = state["package"]["loaded"]["data/gc_seal_shop_items"];
    sol::stack::push(raw, source);
    lua_pushcclosure(raw, LegacyStockLookup, 1);
    lua_setglobal(raw, "legacyGcStockLookup");
    REQUIRE(state.safe_script(R"lua(
        local inputs =
        {
            { 101022 }, { '101022' }, { 101022.75 }, { -1.75 },
            { 4294967296 + 101022 }, { -4294967296 + 101022 },
            { true }, { 'not-a-number' }, {}, { {} }, { {}, 101022 },
            { 101022, 200003 }, { math.huge }, { -math.huge }, { 0 / 0 },
            { 0 }, { 2147483647 }, { 2147483648 }, { 4294967295 },
        }
        for _, arguments in ipairs(inputs) do
            local actual = getGcSealShopItem(unpack(arguments))
            local legacy = legacyGcStockLookup(unpack(arguments))
            assert((actual == nil) == (legacy == nil))
            if actual ~= nil then
                for field, value in pairs(legacy) do
                    assert(actual[field] == value)
                end
                for field, value in pairs(actual) do
                    assert(legacy[field] == value)
                end
            end
        end
        heldGcGetter = getGcSealShopItem
        heldGcRow = heldGcGetter(101022)
        heldGcRow.sealCost = 17
        heldGcRow.companyId = nil
        heldGcRow.extra = 5
        assert(heldGcGetter(101022) == heldGcRow)
        assert(package.loaded['data/gc_seal_shop_items'][101022].sealCost == 1000)
    )lua",
                              sol::script_pass_on_error)
                .valid());

    InstallStockProbe(runtime);
    REQUIRE(state.safe_script(R"lua(
        assert(getGcSealShopItem(101022) ~= heldGcRow)
        assert(getGcSealShopItem(101022).sealCost == 1000)
        assert(getGcSealShopItem(101022).companyId == 1)
        assert(getGcSealShopItem(101022).extra == nil)
        assert(heldGcGetter(101022).sealCost == 17)
        replacementGcSource = {}
        local replacement = {}
        for field, value in pairs(package.loaded['data/gc_seal_shop_items'][101022]) do
            replacement[field] = value
        end
        replacement.sealCost = 25
        replacementGcSource[101022] = replacement
        package.loaded['data/gc_seal_shop_items'] = replacementGcSource
    )lua",
                              sol::script_pass_on_error)
                .valid());
    bahamut::map::LuaHostMapRuntime replacement(host);
    InstallStockProbe(replacement);
    REQUIRE(state.safe_script("assert(getGcSealShopItem(101022).sealCost == 25); assert(heldGcRow.sealCost == 17)",
                              sol::script_pass_on_error)
                .valid());

    bahamut::lua::LuaHost           otherHost(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime otherRuntime(otherHost);
    InstallStockProbe(otherRuntime);
    sol::state_view other(otherHost.RawState());
    REQUIRE(other.safe_script("assert(getGcSealShopItem(101022).sealCost == 1000)",
                              sol::script_pass_on_error)
                .valid());

    REQUIRE(state.safe_script(R"lua(
        package.loaded['data/gc_seal_shop_items'] =
        {
            [101022] = { shopRowId = 101022, itemId = 8013201, itemQuality = '1',
                         itemQuantity = 1, sealCost = 25, rankRequirement = 11,
                         companyId = 1, eventFlagRequirement = 0, itemCategory = 2 },
        }
    )lua",
                              sol::script_pass_on_error)
                .valid());
    REQUIRE_FALSE(bahamut::map::ValidateGcSealShopStock(host).Succeeded());
    const auto failed = replacement.CallActorHook(
        MakeSession(), 23001, "sea0Field01", MakeBlackMarketeerActor(bahamut::map::MakeNpcActorId(23001, 7)), "gcStockMissingHook");
    REQUIRE_FALSE(failed.executed);
    REQUIRE(failed.message.find("failed to install Lua runtime globals") != std::string::npos);
    REQUIRE(state.safe_script("package.loaded['data/gc_seal_shop_items'] = replacementGcSource",
                              sol::script_pass_on_error)
                .valid());
    InstallStockProbe(replacement);
    REQUIRE(state.safe_script("assert(getGcSealShopItem(101022).sealCost == 25)",
                              sol::script_pass_on_error)
                .valid());
    REQUIRE(state.safe_script("package.loaded['data/gc_seal_shop_items'] = nil",
                              sol::script_pass_on_error)
                .valid());
    REQUIRE_FALSE(bahamut::map::ValidateGcSealShopStock(host).Succeeded());
    const auto removed = replacement.CallActorHook(
        MakeSession(), 23001, "sea0Field01", MakeBlackMarketeerActor(bahamut::map::MakeNpcActorId(23001, 7)), "gcStockMissingHook");
    REQUIRE(removed.message.find("required GC stock") != std::string::npos);

    bahamut::lua::LuaHost partialHost(
        std::filesystem::current_path() / "src/test/tests/fixtures/lua/map_runtime_item_data");
    sol::state_view partialState(partialHost.RawState());
    REQUIRE(partialState.safe_script("package.loaded['data/gc_seal_shop_items'] = nil",
                                     sol::script_pass_on_error)
                .valid());
    bahamut::map::LuaHostMapRuntime partialRuntime(partialHost);
    InstallStockProbe(partialRuntime);
    REQUIRE_FALSE(partialState["getGcSealShopItem"].get_type() == sol::type::function);
    REQUIRE(partialState["getItemData"].get_type() == sol::type::function);
}

TEST_CASE("Normal stock preserves getters aliases and view ownership", "[map][lua][map-lua-runtime-shop-bridge]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(bahamut::map::ValidateShopStock(host).Succeeded());
    bahamut::map::LuaHostMapRuntime runtime(host);
    InstallStockProbe(runtime);
    sol::state_view state(host.RawState());
    REQUIRE(state["getShopItem"].get_type() == sol::type::function);
    REQUIRE(state.safe_script(R"lua(
        legacyNormalRows =
        {
            [101001] = { shopItemRowId = 101001, shopId = 101, itemId = 13000001, itemQuality = 1, price = 6000 },
            [1064001] = { shopItemRowId = 1064001, shopId = 4002, itemId = 3920016, itemQuality = 1, price = 2 },
        }
    )lua",
                              sol::script_pass_on_error)
                .valid());
    lua_State*        raw    = host.RawState();
    const sol::object legacy = state["legacyNormalRows"];
    sol::stack::push(raw, legacy);
    lua_pushcclosure(raw, LegacyStockLookup, 1);
    lua_setglobal(raw, "legacyNormalStockLookup");
    REQUIRE(state.safe_script(R"lua(
        local inputs =
        {
            { 101001 }, { '101001' }, { 101001.75 }, { -1.75 }, { 1064001 },
            { 4294967296 + 101001 }, { -4294967296 + 101001 },
            { true }, { 'not-a-number' }, {}, { {} }, { {}, 101001 },
            { 101001, 200003 }, { math.huge }, { -math.huge }, { 0 / 0 },
            { 0 }, { 2147483647 }, { 2147483648 }, { 4294967295 },
        }
        for _, arguments in ipairs(inputs) do
            local actual = getShopItem(unpack(arguments))
            local expected = legacyNormalStockLookup(unpack(arguments))
            assert((actual == nil) == (expected == nil))
            if actual ~= nil then
                for field, value in pairs(expected) do assert(actual[field] == value) end
                for field, value in pairs(actual) do assert(expected[field] == value) end
            end
        end
        assert(package.loaded['data/shops'][4001][1064001].price == 2)
        assert(package.loaded['data/shops'][4002][1064001].price == 2)
        heldNormalGetter = getShopItem
        heldNormalRow = heldNormalGetter(101001)
        heldNormalRow.price = 17
        heldNormalRow.shopId = nil
        heldNormalRow.extra = 5
        assert(heldNormalGetter(101001) == heldNormalRow)
        assert(package.loaded['data/shops'][101][101001].price == 6000)
    )lua",
                              sol::script_pass_on_error)
                .valid());
    InstallStockProbe(runtime);
    REQUIRE(state.safe_script(R"lua(
        assert(getShopItem(101001) ~= heldNormalRow)
        assert(getShopItem(101001).price == 6000 and getShopItem(101001).shopId == 101)
        assert(getShopItem(101001).extra == nil and heldNormalGetter(101001).price == 17)
        replacementNormalSource = { [101] = { [101001] = { itemId = 13000001, itemQuality = 1, price = 25 } } }
        package.loaded['data/shops'] = replacementNormalSource
    )lua",
                              sol::script_pass_on_error)
                .valid());
    bahamut::map::LuaHostMapRuntime replacement(host);
    InstallStockProbe(replacement);
    REQUIRE(state.safe_script("assert(getShopItem(101001).price == 25 and heldNormalRow.price == 17)",
                              sol::script_pass_on_error)
                .valid());
    bahamut::lua::LuaHost           otherHost(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime otherRuntime(otherHost);
    InstallStockProbe(otherRuntime);
    sol::state_view other(otherHost.RawState());
    REQUIRE(other.safe_script("assert(getShopItem(101001).price == 6000)", sol::script_pass_on_error).valid());
    REQUIRE(state.safe_script("package.loaded['data/shops'] = { [101] = { [101001] = { itemId = 13000001, itemQuality = '1', price = 25 } } }",
                              sol::script_pass_on_error)
                .valid());
    REQUIRE_FALSE(bahamut::map::ValidateShopStock(host).Succeeded());
    const auto failed = replacement.CallActorHook(
        MakeSession(), 23001, "sea0Field01", MakeBlackMarketeerActor(bahamut::map::MakeNpcActorId(23001, 7)), "normalStockMissingHook");
    REQUIRE_FALSE(failed.executed);
    REQUIRE(failed.message.find("failed to install Lua runtime globals") != std::string::npos);
    REQUIRE(state.safe_script("package.loaded['data/shops'] = replacementNormalSource", sol::script_pass_on_error).valid());
    InstallStockProbe(replacement);
    REQUIRE(state.safe_script("assert(getShopItem(101001).price == 25)", sol::script_pass_on_error).valid());
    REQUIRE(state.safe_script("package.loaded['data/shops'] = nil", sol::script_pass_on_error).valid());
    REQUIRE_FALSE(bahamut::map::ValidateShopStock(host).Succeeded());
    const auto removed = replacement.CallActorHook(
        MakeSession(), 23001, "sea0Field01", MakeBlackMarketeerActor(bahamut::map::MakeNpcActorId(23001, 7)), "normalStockMissingHook");
    REQUIRE(removed.message.find("required normal stock") != std::string::npos);
}

namespace
{

constexpr std::uint32_t kGcShopSessionId     = 0x100;
constexpr std::uint32_t kGcRankedRow         = 101022;
constexpr std::uint32_t kGcRankedItem        = 8013201;
constexpr std::uint32_t kGcNormalItem        = 3010403;
constexpr std::uint16_t kGcExchangeSealsText = 25275;
constexpr std::uint32_t kGcSeedSeals         = 20000;

struct GcShopCompany
{
    std::uint8_t  company;
    std::uint32_t officerClassId;
    std::uint32_t eightRow;
    std::uint32_t elevenRow;
    std::uint32_t normalRow;
};

constexpr GcShopCompany kGcShopCompanies[] = {
    { 1, 1500202, 102001, 102002, 100001 },
    { 2, 1500203, 202001, 202002, 200001 },
    { 3, 1500201, 302001, 302002, 300001 },
};

bahamut::map::MapSession MakeGcRunSession(std::uint8_t company, std::uint8_t rank, std::uint32_t seals, bool savedEnlistment)
{
    bahamut::map::MapSession session  = MakeGcShopSession(company, 0, seals);
    session.character->gcRankLimsa    = rank;
    session.character->gcRankGridania = rank;
    session.character->gcRankUldah    = rank;
    if (savedEnlistment)
    {
        session.character->completedQuests.push_back(bahamut::map::GrandCompanyEnlistmentQuest(company));
    }
    // Every seal stack exists, so a wrong currency would debit another company's seals.
    for (bahamut::map::CharacterItemPackage& package : session.character->itemPackages)
    {
        if (package.packageId != bahamut::map::kCharacterItemPackageCurrencyCrystals)
        {
            continue;
        }
        for (std::uint32_t other = 1; other <= 3; ++other)
        {
            if (other != company)
            {
                package.items.push_back(MakeInventoryItem(0x600001U + other, 1000200U + other, 9000));
            }
        }
    }
    return session;
}

bahamut::map::MapLuaStaticActorEntry MakeGcOfficerActor(std::uint32_t actorId, std::uint32_t officerClassId)
{
    bahamut::map::MapLuaStaticActorEntry actor = MakeCompanyShopActor(actorId);
    actor.actorClassId                         = officerClassId;
    return actor;
}

std::uint64_t CountGcItem(const bahamut::map::CharacterCore& core, std::uint16_t packageId, std::uint32_t itemId)
{
    std::uint64_t count = 0;
    for (const bahamut::map::CharacterItemPackage& package : core.itemPackages)
    {
        if (package.packageId != packageId)
        {
            continue;
        }
        for (const bahamut::map::CharacterInventoryItem& item : package.items)
        {
            if (item.itemId == itemId)
            {
                count += item.quantity;
            }
        }
    }
    return count;
}

struct GcShopOptions
{
    std::uint8_t  rank            = 11;
    std::uint32_t seals           = kGcSeedSeals;
    bool          installOfficer  = true;
    bool          savedEnlistment = false;
    // The officer reaches the host through the authored-actor lookup projection
    // the production map engine uses, instead of a hand-built actor entry.
    bool productionLookup = false;
};

// One authored CompanyShop placement in the zone the fixture registers.
bahamut::map::ScriptActorLookup MakeGcOfficerLookup(const GcShopCompany& company, bool enabled)
{
    if (!enabled)
    {
        return {};
    }
    bahamut::map::ScriptActorSpawn spawn;
    spawn.spawnId                                              = 1;
    spawn.actorClassId                                         = company.officerClassId;
    spawn.uniqueId                                             = "GcOfficer";
    spawn.zoneId                                               = 23001;
    spawn.classPath                                            = "/Chara/Npc/Populace/PopulaceCompanyShop";
    spawn.className                                            = "PopulaceCompanyShop";
    const bahamut::map::ZoneRegistry                  registry = MakeZoneRegistry();
    const std::vector<bahamut::map::ScriptActorSpawn> spawns{ spawn };
    bahamut::map::ScriptActorLookupBuildResult        built = bahamut::map::BuildScriptActorLookup(spawns, registry);
    REQUIRE(built.Succeeded());
    return std::move(built.lookup);
}

// One CompanyShop interaction over the production script, shop globals and
// stock, with the officer configured as a manual host actor.
struct GcShopRun
{
    bahamut::map::ScriptActorLookup                           scriptLookup;
    std::uint32_t                                             actorId;
    std::uint32_t                                             officerClassId;
    bahamut::map::MapSession                                  seed;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface;
    bahamut::lua::LuaHost                                     host;
    bahamut::map::LuaHostMapRuntime                           luaRuntime;
    bahamut::map::ZoneRegistry                                zoneRegistry;
    bahamut::map::SeededMapRuntime                            runtime;
    std::uint32_t                                             step = 0;

    explicit GcShopRun(const GcShopCompany& company, const GcShopOptions& options = {})
    : scriptLookup(MakeGcOfficerLookup(company, options.productionLookup))
    , actorId(
          options.productionLookup ? scriptLookup.Entries().front().actorId : bahamut::map::MakeNpcActorId(23001, 8))
    , officerClassId(company.officerClassId)
    , seed(MakeGcRunSession(company.company, options.rank, options.seals, options.savedEnlistment))
    , dbInterface(*seed.character)
    , host(ProjectScriptsRoot())
    , luaRuntime(
          host,
          {},
          options.productionLookup ? bahamut::map::BuildMapLuaScriptActorEntries(scriptLookup)
          : options.installOfficer ? std::vector<bahamut::map::MapLuaStaticActorEntry>{ MakeGcOfficerActor(actorId, company.officerClassId) }
                                   : std::vector<bahamut::map::MapLuaStaticActorEntry>{},
          {},
          {},
          {})
    , zoneRegistry(MakeZoneRegistry())
    , runtime(zoneRegistry, luaRuntime)
    {
        luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
        runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
        static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kGcShopSessionId, true }));
    }

    bahamut::map::MapSession& Live()
    {
        bahamut::map::MapSession* session = runtime.Sessions().GetSession(kGcShopSessionId);
        REQUIRE(session != nullptr);
        return *session;
    }

    // The saved rows hold the finished Limsa enlistment and rank 11 while the
    // live session still shows rank 10 under an unknown outcome.
    void HoldSavedLimsaEnlistment()
    {
        bahamut::map::MapSession& live = Live();
        live.character->gcRankLimsa    = 10;
        live.questOutcomeReload        = bahamut::map::QuestOutcomeReload{ bahamut::map::GrandCompanyEnlistmentQuest(1), false, {} };
    }

    bahamut::map::MapRuntimeResult Update(const std::vector<std::uint8_t>& tail)
    {
        const auto packet = BuildEventUpdatePacket(
            kGcShopSessionId, actorId, 0x411 + step, 0x511 + step, 0x611 + step, 3, tail);
        ++step;
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(runtime, *packet);
    }

    bahamut::map::MapRuntimeResult Start()
    {
        const auto packet = BuildEventStartPacket(
            kGcShopSessionId, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(runtime, *packet);
    }

    // Leaves the coroutine parked at the shop menu ask.
    void OpenShop()
    {
        static_cast<void>(Start());
        static_cast<void>(Update(LuaNilTail()));
        static_cast<void>(Update(LuaNumberTail({ 1 })));
        static_cast<void>(Update(LuaNilTail()));
    }

    // After a refusal the script closes the menu and returns to the main menu.
    void ReopenShop()
    {
        static_cast<void>(Update(LuaNilTail()));
        static_cast<void>(Update(LuaNumberTail({ 1 })));
        static_cast<void>(Update(LuaNilTail()));
    }

    bahamut::map::MapRuntimeResult Choose(std::uint32_t shopRowId)
    {
        return Update(LuaNumberTail({ 0, static_cast<std::int32_t>(shopRowId) }));
    }

    std::vector<RecordedInventoryOperation> Mutations()
    {
        return RecordedInventoryOperations(dbInterface.db, { &(*seed.character) });
    }

    bahamut::map::CharacterCore Saved()
    {
        bahamut::map::CharacterLoadResult loaded = bahamut::map::LoadCharacterCore(seed.character->id);
        REQUIRE(loaded.Succeeded());
        return *loaded.character;
    }
};

// The seal stack is debited in place, or removed when the price takes all of it.
bool IsSealDebitThenItem(
    const std::vector<RecordedInventoryOperation>& operations,
    std::uint8_t                                   company,
    std::uint32_t                                  cost,
    std::uint32_t                                  itemId,
    std::uint32_t                                  quantity,
    std::uint32_t                                  sealsBefore = kGcSeedSeals)
{
    if (operations.size() != 2 || operations[0].packageId != bahamut::map::kCharacterItemPackageCurrencyCrystals ||
        operations[0].item.itemId != 1000200U + company)
    {
        return false;
    }
    const bool debited = cost == sealsBefore
                             ? operations[0].kind == bahamut::map::ItemChangeKind::RemoveItem && operations[0].item.quantity == cost
                             : operations[0].kind == bahamut::map::ItemChangeKind::UpdateItemQuantity &&
                                   operations[0].item.quantity == sealsBefore - cost;
    return debited && operations[1].kind == bahamut::map::ItemChangeKind::AddItem &&
           operations[1].packageId == bahamut::map::kCharacterItemPackageNormal &&
           operations[1].item.itemId == itemId && operations[1].item.quantity == quantity;
}

// The statements after the last character-row lock are the buying batch. Past the
// reads and the transaction frame it may write only inventory rows, so no rank,
// company, quest or other character state changes with the purchase.
bool BuyingBatchWritesOnlyInventory(
    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall>& calls,
    std::size_t                                                                           from,
    std::size_t&                                                                          inventoryWrites)
{
    std::size_t lock = calls.size();
    for (std::size_t index = from; index < calls.size(); ++index)
    {
        if (calls[index].query == bahamut::map::kLockCharacterRowSql)
        {
            lock = index;
        }
    }
    inventoryWrites = 0;
    if (lock == calls.size())
    {
        return false;
    }
    for (std::size_t index = lock + 1; index < calls.size(); ++index)
    {
        const std::string& query = calls[index].query;
        if (query == bahamut::map::kInsertServerItemSql || query == bahamut::map::kInsertCharacterInventoryItemSql ||
            query == bahamut::map::kUpdateServerItemQuantitySql || query == bahamut::map::kDeleteCharacterInventoryItemSql)
        {
            ++inventoryWrites;
        }
        else if (!query.starts_with("SELECT") && query != "START TRANSACTION" && query != "COMMIT")
        {
            return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("CompanyShop refuses retained event rows at raw 18 and sells normal stock", "[map][lua][map-lua-runtime-shop-bridge]")
{
    for (const GcShopCompany& company : kGcShopCompanies)
    {
        INFO("company " << static_cast<int>(company.company));
        GcShopRun run(company);
        run.OpenShop();
        for (const std::uint32_t row : { company.eightRow, company.elevenRow })
        {
            INFO("event row " << row);
            const bahamut::map::MapRuntimeResult refused = run.Choose(row);
            REQUIRE(ContainsRunEventFunction(refused, "eventShopMenuClose"));
            REQUIRE_FALSE(ContainsGameMessageWithActorTextId(refused, kGcExchangeSealsText));
            REQUIRE(run.Mutations().empty());
            run.ReopenShop();
        }

        // The same rank, seals and capacity buy normal stock, so availability alone refused.
        const bahamut::map::MapRuntimeResult bought = run.Choose(company.normalRow);
        REQUIRE(ContainsGameMessageWithActorTextId(bought, kGcExchangeSealsText));
        REQUIRE(IsSealDebitThenItem(run.Mutations(), company.company, 20, kGcNormalItem, 10));
    }
}

TEST_CASE("CompanyShop reads the shared native event work through the current handle", "[map][lua][map-lua-runtime-shop-bridge]")
{
    const bool                      calamity = GENERATE(false, true);
    const bahamut::map::MapSettings prior    = bahamut::map::ActiveMapSettings();
    bahamut::map::MapSettings       settings = prior;
    settings.calamityMode                    = calamity;
    bahamut::map::SetActiveMapSettings(settings);

    GcShopRun       run(kGcShopCompanies[0]);
    sol::state_view state(run.host.RawState());
    REQUIRE(state.safe_script(R"lua(
        seenEventWork = nil
        local normalize = bahamut.shop.normalizeEventContext
        bahamut.shop.normalizeEventContext = function(raw)
            seenEventWork = raw
            return normalize(raw)
        end
    )lua",
                              sol::script_pass_on_error)
                .valid());
    run.OpenShop();
    static_cast<void>(run.Choose(kGcShopCompanies[0].eightRow));
    const sol::object seen = state["seenEventWork"];
    INFO("raw work seen by the resumed script through the player table, whose method comes from the callback descriptor");
    REQUIRE(seen.is<double>());
    bahamut::map::SetActiveMapSettings(prior);
    REQUIRE(static_cast<std::uint16_t>(seen.as<double>()) == (calamity ? 20U : 18U));
    REQUIRE(run.Mutations().empty());
}

TEST_CASE("CompanyShop admits a parked return against the current rank company and officer", "[map][lua][map-lua-runtime-shop-bridge]")
{
    SECTION("a rank earned while parked buys the row")
    {
        INFO("Limsa officer, rank 10 at the open, rank 11 live when the ranked row returns");
        GcShopRun run(kGcShopCompanies[0], { .rank = 10 });
        run.OpenShop();
        run.Live().character->gcRankLimsa           = 11;
        const bahamut::map::MapRuntimeResult bought = run.Choose(kGcRankedRow);
        REQUIRE(ContainsGameMessageWithActorTextId(bought, kGcExchangeSealsText));
        REQUIRE(IsSealDebitThenItem(run.Mutations(), 1, 1000, kGcRankedItem, 1));
    }
    SECTION("a rank lost while parked refuses the row")
    {
        INFO("Limsa officer, rank 11 at the open, rank 10 live when the ranked row returns");
        GcShopRun run(kGcShopCompanies[0]);
        run.OpenShop();
        run.Live().character->gcRankLimsa = 10;
        REQUIRE(ContainsRunEventFunction(run.Choose(kGcRankedRow), "eventShopMenuClose"));
        REQUIRE(run.Mutations().empty());
    }
    SECTION("a company change while parked refuses the old company's row")
    {
        INFO("Limsa officer, live company becomes 2 while the Limsa normal row returns");
        GcShopRun run(kGcShopCompanies[0]);
        run.OpenShop();
        run.Live().character->gcCurrent = 2;
        REQUIRE(ContainsRunEventFunction(run.Choose(kGcShopCompanies[0].normalRow), "eventShopMenuClose"));
        REQUIRE(run.Mutations().empty());
    }
    SECTION("a removed officer cannot purchase")
    {
        INFO("the officer source is cleared while the menu is parked");
        GcShopRun run(kGcShopCompanies[0], { .installOfficer = false });
        run.luaRuntime.SetAllSaintsWakeActors({ MakeGcOfficerActor(run.actorId, run.officerClassId) });
        run.OpenShop();
        run.luaRuntime.SetAllSaintsWakeActors({});
        const bahamut::map::MapRuntimeResult refused = run.Choose(kGcShopCompanies[0].normalRow);
        // The handle freshness fence fails the resume itself before any purchase.
        REQUIRE(refused.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
        REQUIRE_FALSE(ContainsGameMessageWithActorTextId(refused, kGcExchangeSealsText));
        REQUIRE(run.Mutations().empty());
    }
    SECTION("a replaced non-officer source cannot purchase")
    {
        INFO("the officer source is replaced by a non-officer actor with the same id");
        GcShopRun run(kGcShopCompanies[0], { .installOfficer = false });
        run.luaRuntime.SetAllSaintsWakeActors({ MakeGcOfficerActor(run.actorId, run.officerClassId) });
        run.OpenShop();
        run.luaRuntime.SetAllSaintsWakeActors({ MakeBlackMarketeerActor(run.actorId) });
        const bahamut::map::MapRuntimeResult refused = run.Choose(kGcShopCompanies[0].normalRow);
        // The handle freshness fence fails the resume itself before any purchase.
        REQUIRE(refused.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
        REQUIRE_FALSE(ContainsGameMessageWithActorTextId(refused, kGcExchangeSealsText));
        REQUIRE(run.Mutations().empty());
    }
}

TEST_CASE("CompanyShop settles with exact seals bundle and one coupled save", "[map][lua][map-lua-runtime-shop-bridge]")
{
    SECTION("a short seal balance refuses without a write")
    {
        INFO("Twin Adder officer, 19 seals against a price of 20");
        GcShopRun run(kGcShopCompanies[1], { .seals = 19 });
        run.OpenShop();
        const bahamut::map::MapRuntimeResult refused = run.Choose(kGcShopCompanies[1].normalRow);
        REQUIRE_FALSE(ContainsGameMessageWithActorTextId(refused, kGcExchangeSealsText));
        REQUIRE(run.Mutations().empty());
    }
    SECTION("a fault between the debit and the item write keeps both old states")
    {
        INFO("Twin Adder officer, the item insert fails once with a deadlock");
        GcShopRun run(kGcShopCompanies[1]);
        run.OpenShop();
        run.dbInterface.db.onFailureOnce(std::string(bahamut::map::kInsertServerItemSql), 1213);
        const bahamut::map::MapRuntimeResult failed = run.Choose(kGcShopCompanies[1].normalRow);
        REQUIRE_FALSE(ContainsGameMessageWithActorTextId(failed, kGcExchangeSealsText));
        const bahamut::map::CharacterCore saved = run.Saved();
        REQUIRE(CountGcItem(saved, bahamut::map::kCharacterItemPackageCurrencyCrystals, 1000202) == 20000);
        REQUIRE(CountGcItem(saved, bahamut::map::kCharacterItemPackageNormal, kGcNormalItem) == 0);
        REQUIRE(CountGcItem(*run.Live().character, bahamut::map::kCharacterItemPackageCurrencyCrystals, 1000202) == 20000);
    }
}

TEST_CASE("CompanyShop applies a saved enlistment outcome before admitting the returned row", "[map][lua][map-lua-runtime-shop-bridge]")
{
    SECTION("the EventUpdate return buys at the applied rank")
    {
        INFO("live rank 10, saved rank 11 under a saved enlistment outcome");
        GcShopRun run(kGcShopCompanies[0], { .savedEnlistment = true });
        run.OpenShop();
        run.HoldSavedLimsaEnlistment();
        REQUIRE(run.Live().character->gcRankLimsa == 10);
        const std::size_t                    callsBefore = run.dbInterface.db.calls().size();
        const bahamut::map::MapRuntimeResult bought      = run.Choose(kGcRankedRow);
        REQUIRE_FALSE(run.Live().questOutcomeReload.has_value());
        REQUIRE(run.Live().character->gcRankLimsa == 11);
        REQUIRE(ContainsGameMessageWithActorTextId(bought, kGcExchangeSealsText));
        REQUIRE(IsSealDebitThenItem(run.Mutations(), 1, 1000, kGcRankedItem, 1));

        // Admission came from the applied state, so the buying batch itself only writes the
        // seal debit and the item. No service operation leaves with it, and the company and
        // ranks stay as the reload applied them, live and saved.
        std::size_t inventoryWrites = 0;
        INFO("statements issued by the resumed purchase");
        REQUIRE(bought.error == bahamut::map::MapRuntimeError::None);
        REQUIRE(BuyingBatchWritesOnlyInventory(run.dbInterface.db.calls(), callsBefore, inventoryWrites));
        REQUIRE(inventoryWrites == 3);
        REQUIRE(bought.backendSends.empty());
        const bahamut::map::CharacterCore saved = run.Saved();
        REQUIRE(run.Live().character->gcCurrent == 1);
        REQUIRE(saved.gcCurrent == 1);
        REQUIRE(saved.gcRankLimsa == 11);
        REQUIRE(saved.gcRankGridania == 11);
        REQUIRE(saved.gcRankUldah == 11);
    }
    SECTION("a failed reload read keeps the hold and the wait, then a retry buys")
    {
        INFO("the first outcome read fails, the retry succeeds");
        GcShopRun run(kGcShopCompanies[0], { .savedEnlistment = true });
        run.OpenShop();
        run.HoldSavedLimsaEnlistment();
        run.dbInterface.db.onFailureOnce(std::string(bahamut::map::kLockCharacterRowSql), 2013);
        const bahamut::map::MapRuntimeResult held = run.Choose(kGcRankedRow);
        REQUIRE(run.Live().questOutcomeReload.has_value());
        REQUIRE(run.Live().eventCoroutineWait.has_value());
        REQUIRE(run.Live().character->gcRankLimsa == 10);
        REQUIRE_FALSE(ContainsRunEventFunction(held, "eventShopMenuClose"));
        REQUIRE_FALSE(ContainsGameMessageWithActorTextId(held, kGcExchangeSealsText));
        REQUIRE(run.Mutations().empty());

        const bahamut::map::MapRuntimeResult bought = run.Choose(kGcRankedRow);
        REQUIRE_FALSE(run.Live().questOutcomeReload.has_value());
        REQUIRE(ContainsGameMessageWithActorTextId(bought, kGcExchangeSealsText));
        REQUIRE(IsSealDebitThenItem(run.Mutations(), 1, 1000, kGcRankedItem, 1));
    }
    SECTION("an EventStart that resumes the parked owner recovers first and buys nothing from empty arguments")
    {
        INFO("EventStart for the parked owner with a seeded expected start");
        GcShopRun run(kGcShopCompanies[0], { .savedEnlistment = true });
        run.OpenShop();
        run.Live().eventCoroutineWait->expectedEventStart =
            bahamut::map::MapEventCoroutineWait::EventStart{ run.actorId, 3, "talkDefault" };
        run.HoldSavedLimsaEnlistment();
        const bahamut::map::MapRuntimeResult resumed = run.Start();
        REQUIRE_FALSE(run.Live().questOutcomeReload.has_value());
        REQUIRE(run.Live().character->gcRankLimsa == 11);
        REQUIRE(ContainsRunEventFunction(resumed, "eventShopMenuClose"));
        REQUIRE(run.Mutations().empty());
    }
    SECTION("a failed read at a resuming EventStart does not resume the parked coroutine")
    {
        INFO("EventStart for the parked owner while the outcome read fails");
        GcShopRun run(kGcShopCompanies[0], { .savedEnlistment = true });
        run.OpenShop();
        run.Live().eventCoroutineWait->expectedEventStart =
            bahamut::map::MapEventCoroutineWait::EventStart{ run.actorId, 3, "talkDefault" };
        run.HoldSavedLimsaEnlistment();
        run.dbInterface.db.onFailureOnce(std::string(bahamut::map::kLockCharacterRowSql), 2013);
        const bahamut::map::MapRuntimeResult held = run.Start();
        REQUIRE(run.Live().questOutcomeReload.has_value());
        REQUIRE(run.Live().eventCoroutineWait.has_value());
        REQUIRE_FALSE(ContainsRunEventFunction(held, "eventShopMenuClose"));
        REQUIRE(run.Mutations().empty());
    }
    SECTION("a fresh EventStart under a hold dispatches only after reload")
    {
        INFO("no parked wait, the first outcome read fails and the second succeeds");
        GcShopRun run(kGcShopCompanies[0], { .savedEnlistment = true });
        run.HoldSavedLimsaEnlistment();
        run.dbInterface.db.onFailureOnce(std::string(bahamut::map::kLockCharacterRowSql), 2013);
        const bahamut::map::MapRuntimeResult held = run.Start();
        REQUIRE(run.Live().questOutcomeReload.has_value());
        REQUIRE_FALSE(run.Live().eventCoroutineWait.has_value());
        REQUIRE_FALSE(ContainsRunEventFunction(held, "eventTalkPreJoin"));

        const bahamut::map::MapRuntimeResult started = run.Start();
        REQUIRE_FALSE(run.Live().questOutcomeReload.has_value());
        REQUIRE(ContainsRunEventFunction(started, "eventTalkPreJoin"));
    }
}

TEST_CASE("CompanyShop ignores a response whose owner changed during reload", "[map][lua][map-lua-runtime-shop-bridge]")
{
    SECTION("the host officer source is replaced")
    {
        INFO("the officer source changes while the outcome read is in flight");
        GcShopRun                                  run(kGcShopCompanies[0], { .installOfficer = false, .savedEnlistment = true });
        const bahamut::map::MapLuaStaticActorEntry officer = MakeGcOfficerActor(run.actorId, run.officerClassId);
        run.luaRuntime.SetAllSaintsWakeActors({ officer });
        run.OpenShop();
        run.HoldSavedLimsaEnlistment();
        const std::uint64_t coroutineId = run.Live().eventCoroutineWait->coroutineId;
        run.dbInterface.db.onNextRealQuery(std::string(bahamut::map::kLockCharacterRowSql), [&run, officer]
                                           {
                                               bahamut::map::MapLuaStaticActorEntry replacement = officer;
                                               replacement.actorName                            = "ReplacementOfficer";
                                               run.luaRuntime.SetAllSaintsWakeActors({ replacement });
                                           });
        const bahamut::map::MapRuntimeResult ignored = run.Choose(kGcRankedRow);
        REQUIRE_FALSE(ContainsRunEventFunction(ignored, "eventShopMenuClose"));
        REQUIRE_FALSE(ContainsGameMessageWithActorTextId(ignored, kGcExchangeSealsText));
        REQUIRE(run.Mutations().empty());
        REQUIRE(run.Live().eventCoroutineWait.has_value());
        REQUIRE(run.Live().eventCoroutineWait->coroutineId == coroutineId);
    }
    SECTION("the current event is replaced")
    {
        INFO("the current event name changes while the outcome read is in flight");
        GcShopRun run(kGcShopCompanies[0], { .savedEnlistment = true });
        run.OpenShop();
        run.HoldSavedLimsaEnlistment();
        run.dbInterface.db.onNextRealQuery(std::string(bahamut::map::kLockCharacterRowSql), [&run]
                                           {
                                               run.Live().currentEventName = "replacementEvent";
                                           });
        const bahamut::map::MapRuntimeResult ignored = run.Choose(kGcRankedRow);
        REQUIRE_FALSE(ContainsRunEventFunction(ignored, "eventShopMenuClose"));
        REQUIRE(run.Mutations().empty());
        REQUIRE(run.Live().currentEventName == "replacementEvent");
        REQUIRE(run.Live().eventCoroutineWait.has_value());
    }
    SECTION("the session registration is replaced")
    {
        INFO("the registration generation advances while the outcome read is in flight");
        GcShopRun run(kGcShopCompanies[0], { .savedEnlistment = true });
        run.OpenShop();
        run.HoldSavedLimsaEnlistment();
        const std::uint64_t registration = run.Live().registrationGeneration;
        run.dbInterface.db.onNextRealQuery(std::string(bahamut::map::kLockCharacterRowSql), [&run]
                                           {
                                               ++run.Live().registrationGeneration;
                                           });
        const bahamut::map::MapRuntimeResult ignored = run.Choose(kGcRankedRow);
        REQUIRE_FALSE(ContainsRunEventFunction(ignored, "eventShopMenuClose"));
        REQUIRE(run.Mutations().empty());
        REQUIRE(run.Live().registrationGeneration == registration + 1);
        REQUIRE(run.Live().eventCoroutineWait.has_value());
    }
}

TEST_CASE("CompanyShop resumes against the currently accepted stock", "[map][lua][map-lua-runtime-shop-bridge]")
{
    SECTION("a replaced accepted source prices the returned row")
    {
        INFO("row 100001 is re-priced to 25 seals while the menu is parked");
        GcShopRun       run(kGcShopCompanies[0]);
        sol::state_view state(run.host.RawState());
        run.OpenShop();
        REQUIRE(state.safe_script(R"lua(
            local row = {}
            for field, value in pairs(package.loaded['data/gc_seal_shop_items'][100001]) do
                row[field] = value
            end
            row.sealCost = 25
            package.loaded['data/gc_seal_shop_items'] = { [100001] = row }
        )lua",
                                  sol::script_pass_on_error)
                    .valid());
        const bahamut::map::MapRuntimeResult bought = run.Choose(100001);
        REQUIRE(ContainsGameMessageWithActorTextId(bought, kGcExchangeSealsText));
        REQUIRE(IsSealDebitThenItem(run.Mutations(), 1, 25, kGcNormalItem, 10));
    }
    SECTION("a malformed replacement cannot purchase")
    {
        INFO("the accepted stock is replaced by a row with a string quality");
        GcShopRun       run(kGcShopCompanies[0]);
        sol::state_view state(run.host.RawState());
        run.OpenShop();
        REQUIRE(state.safe_script(R"lua(
            package.loaded['data/gc_seal_shop_items'] =
            {
                [100001] = { shopRowId = 100001, itemId = 3010403, itemQuality = '1',
                             itemQuantity = 10, sealCost = 1, rankRequirement = 0,
                             companyId = 1, eventFlagRequirement = 0, itemCategory = 1 },
            }
        )lua",
                                  sol::script_pass_on_error)
                    .valid());
        const bahamut::map::MapRuntimeResult refused = run.Choose(100001);
        REQUIRE_FALSE(ContainsGameMessageWithActorTextId(refused, kGcExchangeSealsText));
        REQUIRE(run.Mutations().empty());
    }
}

TEST_CASE("CompanyShop keeps an uncertain seal save from publishing or repeating", "[map][lua][map-lua-runtime-shop-bridge]")
{
    INFO("Twin Adder officer, the save reply of the purchase is lost");
    GcShopRun run(kGcShopCompanies[1]);
    run.OpenShop();
    run.dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
    const bahamut::map::MapRuntimeResult lost = run.Choose(kGcShopCompanies[1].normalRow);
    REQUIRE_FALSE(ContainsGameMessageWithActorTextId(lost, kGcExchangeSealsText));
    REQUIRE(run.Live().airshipInventoryStatus != bahamut::map::AirshipInventoryStatus::Current);

    // The debit saved, the live rows keep the old state, and a new talk is held.
    const bahamut::map::CharacterCore saved = run.Saved();
    REQUIRE(CountGcItem(saved, bahamut::map::kCharacterItemPackageCurrencyCrystals, 1000202) == 19980);
    REQUIRE(CountGcItem(saved, bahamut::map::kCharacterItemPackageNormal, kGcNormalItem) == 10);
    REQUIRE(CountGcItem(*run.Live().character, bahamut::map::kCharacterItemPackageCurrencyCrystals, 1000202) == 20000);
    const std::size_t                    writes = run.Mutations().size();
    const bahamut::map::MapRuntimeResult held   = run.Start();
    REQUIRE_FALSE(ContainsRunEventFunction(held, "eventTalkPreJoin"));
    REQUIRE(run.Mutations().size() == writes);

    run.runtime.TickInventoryReload();
    REQUIRE(run.Live().airshipInventoryStatus == bahamut::map::AirshipInventoryStatus::Current);
    REQUIRE(CountGcItem(*run.Live().character, bahamut::map::kCharacterItemPackageCurrencyCrystals, 1000202) == 19980);
    REQUIRE(CountGcItem(*run.Live().character, bahamut::map::kCharacterItemPackageNormal, kGcNormalItem) == 10);
    REQUIRE(run.Mutations().size() == writes);
}

TEST_CASE("CompanyShop recovers a lookup-projected officer before admitting the returned row", "[map][lua][map-lua-runtime-shop-bridge]")
{
    INFO("authored placement of the Limsa officer, live rank 10, saved rank 11 under a saved enlistment");
    GcShopRun run(kGcShopCompanies[0], { .savedEnlistment = true, .productionLookup = true });
    REQUIRE(run.scriptLookup.ActorCount() == 1);
    run.OpenShop();
    run.HoldSavedLimsaEnlistment();
    REQUIRE(run.Live().character->gcRankLimsa == 10);
    const bahamut::map::MapRuntimeResult bought = run.Choose(kGcRankedRow);
    REQUIRE_FALSE(run.Live().questOutcomeReload.has_value());
    REQUIRE(run.Live().character->gcRankLimsa == 11);
    REQUIRE(ContainsGameMessageWithActorTextId(bought, kGcExchangeSealsText));
    REQUIRE(IsSealDebitThenItem(run.Mutations(), 1, 1000, kGcRankedItem, 1));
}

// Defined with the map runtime test helpers.
void PrimeSecondSession(std::vector<bahamut::test::TestChar>& characterFixtures, bahamut::map::MapRuntime& runtime, std::uint32_t sessionId);

TEST_CASE("the market entrance script opens the item search until the next zone change", "[map][search][item-search][map-lua-runtime-shop-bridge]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t kBuyer  = 0x100;
    constexpr std::uint32_t kSeller = 0x101;
    constexpr std::uint32_t kSword  = 4030001;

    const std::uint32_t                actorId = MakeNpcActorId(23001, 9);
    bahamut::lua::LuaHost              host(ProjectScriptsRoot());
    const std::vector<MapLuaItemEntry> items = { { kSword, "Bronze Gladius", "weapon", 1, 0, false, false } };
    LuaHostMapRuntime                  luaRuntime(
        host, {}, { MapLuaStaticActorEntry{ actorId, "market_entrance", 1090238, "chara/npc/object/MarketEntrance", "MarketEntrance" } }, items);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    ZoneRegistry zoneRegistry = MakeZoneRegistry();
    for (const std::uint32_t id : { 133U, 134U })
    {
        ZoneDefinition zone;
        zone.id        = id;
        zone.zoneName  = "sea0Town01";
        zone.regionId  = 101;
        zone.classPath = "/Area/Zone/ZoneMasterSeaS0";
        REQUIRE(zoneRegistry.AddZone(std::move(zone)) == ZoneRegistryError::None);
    }
    SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kBuyer, true }));
    bahamut::test::PlayerSpec spec;
    spec.sessionId = kSeller;
    spec.name      = "Entrance Seller";
    std::vector<bahamut::test::TestChar> fixtures;
    fixtures.push_back(bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(spec)));
    PrimeSecondSession(fixtures, runtime, kSeller);

    MapSession* seller = runtime.Sessions().GetSession(kSeller);
    REQUIRE(seller);
    seller->zoneId         = 134;
    seller->zoneInComplete = true;
    seller->character->vars.push_back({ "marketDistrict", 1, 0 });
    CharacterInventoryItem listing{ 1, kSword, 1, 1, std::nullopt, std::nullopt };
    listing.dealing                   = CharacterItemDealing{};
    listing.dealing->dealingMode      = kBazaarDealingMode;
    listing.dealing->dealingTag       = kBazaarDealingTag;
    listing.dealing->dealingAttached2 = 900;
    listing.dealing->bazaarMode       = 11;
    std::erase_if(seller->character->itemPackages, [](const auto& package)
                  {
                      return package.packageId == kCharacterItemPackageBazaar;
                  });
    seller->character->itemPackages.push_back({ kCharacterItemPackageBazaar, { listing } });

    MapSession* buyer = runtime.Sessions().GetSession(kBuyer);
    REQUIRE((buyer && buyer->character));
    buyer->character->parameters.hp = 100U;
    const std::uint32_t home        = buyer->zoneId;

    // The number of items a text search for the sword lists.
    const auto found = [&]() -> std::uint32_t
    {
        std::vector<std::uint8_t> payload(280, 0);
        payload[0]             = 202;
        const std::string text = "gladius";
        std::copy(text.begin(), text.end(), payload.begin() + 0x18);
        const auto packet = bahamut::protocol::MakeGameMessageSubPacket(0x01DF, kBuyer, payload);
        REQUIRE(packet);
        const auto result = ProcessClientSubPacket(runtime, *packet);
        REQUIRE(result.Succeeded());
        REQUIRE(result.clientSends.size() == 3U);
        return result.clientSends[1].payload[0];
    };

    CHECK(found() == 0U);

    const auto talk = BuildEventStartPacket(kBuyer, actorId, actorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    REQUIRE(talk);
    REQUIRE(ProcessClientSubPacket(runtime, *talk).Succeeded());
    CHECK(found() == 1U);

    for (const std::uint32_t zoneId : { std::uint32_t{ 133 }, home })
    {
        MapRuntimeResult moved;
        REQUIRE(runtime.Movement().ChangePlayerZone(moved, kBuyer, zoneId, {}, 3, std::nullopt, 0));
    }
    CHECK(found() == 0U);
}
