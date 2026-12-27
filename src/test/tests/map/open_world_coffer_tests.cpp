#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "actor/actor_event_conditions_json.h"
#include "actor/script/open_world_coffer_actors.h"
#include "data/loader.h"
#include "data/open_world_coffers.h"
#include "harness/starter_actions.h"
#include "harness/test_application.h"
#include "harness/test_game_messages.h"
#include "inventory/item_package.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "map_runtime_tests_common.h"
#include "map_static_data.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <utility>

namespace
{

using namespace bahamut::map;

ActorEventConditions CofferConditions()
{
    // sql/actor_class.sql: @TALK_NOTICE_CONDITIONS, used by class 1200161.
    const auto conditions = ParseActorEventConditions(R"({"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]})");
    REQUIRE(conditions);
    return *conditions;
}

bool HasCofferMessage(const EventRuntimeResult& result, std::uint16_t message)
{
    return std::any_of(result.clientSends.begin(), result.clientSends.end(), [message](const auto& packet)
                       {
                           return HasOpcode(packet, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1) &&
                                  packet.payload.size() >= 8 && ReadUInt16At(packet.payload, 4) == message &&
                                  ReadUInt16At(packet.payload, 6) == bahamut::protocol::map::kMessageTypeSystem;
                       });
}

// OBTAIN_ITEM in scripts/enum/game_message.lua; its Lua params pick any of the game message opcodes.
std::size_t CountObtainNotices(std::span<const bahamut::protocol::SubPacket> packets)
{
    return bahamut::test::CountGameMessages(packets, 25246);
}

bool RemovesCoffer(std::span<const bahamut::protocol::SubPacket> packets, std::uint32_t actorId)
{
    return std::any_of(packets.begin(), packets.end(), [actorId](const auto& packet)
                       {
                           return HasOpcode(packet, bahamut::protocol::MapServerOpcode::RemoveActor) && packet.header.sourceId == actorId;
                       });
}

CharacterCore CofferCharacter(bool hasKey, bool full, bool heldUnique = false)
{
    auto  character = MakeCharacter();
    auto* normal    = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    if (hasKey)
    {
        normal->items.push_back({ 5001, 10011138, full ? 1U : 2U, 1 });
    }
    if (heldUnique)
    {
        normal->items.push_back({ 5002, 10007005, 1, 1 });
    }
    if (full)
    {
        const auto capacity = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal).value();
        while (normal->items.size() < capacity)
        {
            normal->items.push_back({ 6000 + normal->items.size(), 4070001, 1, 1 });
        }
    }
    return character;
}

struct CofferFixture
{
    CofferFixture(bool hasKey = true, bool full = false, bool heldUnique = false, bool withGil = false, bool crystal = false)
    : dbInterface(CofferCharacter(hasKey, full, heldUnique))
    , zones(MakeZoneRegistry())
    , runtime(zones, lua)
    {
        MapLuaItemEntry reward;
        reward.itemId   = 10007005;
        reward.maxStack = 99;
        reward.isRare   = heldUnique;
        lua.itemDataEntries.push_back(reward);
        MapLuaItemEntry fallback;
        fallback.itemId   = 3020403;
        fallback.maxStack = 99;
        lua.itemDataEntries.push_back(fallback);
        MapLuaItemEntry gil;
        gil.itemId   = 1000001;
        gil.maxStack = 999999999;
        lua.itemDataEntries.push_back(gil);
        REQUIRE(LoginHarnessPlayer(runtime, 0x100));
        REQUIRE(RegisterZonePlayer(runtime, zones, 0x100, 23001));
        MapLuaItemEntry shard;
        shard.itemId   = 1000003;
        shard.maxStack = 9999;
        lua.itemDataEntries.push_back(shard);
        data::OpenWorldCoffer definition;
        definition.id             = "test";
        definition.name           = "Treasure Coffer";
        definition.zoneId         = 23001;
        definition.keyItemId      = 10011138;
        definition.respawnSeconds = 2;
        definition.positions      = { { { 0, 0, 0, 0 }, 1 } };
        definition.loot           = { { crystal ? 1000003U : 10007005U, 1, 1 } };
        if (withGil)
        {
            definition.gilMin = 50;
            definition.gilMax = 50;
        }
        if (heldUnique)
        {
            definition.loot.push_back({ 3020403, 1, 1 });
        }
        auto actors = data::BuildOpenWorldCofferActors(std::span{ &definition, 1 }, zones, {}, {}, CofferConditions());
        REQUIRE(actors.size() == 1);
        actorId = actors.front().actorId;
        runtime.SetOpenWorldCoffers({ definition }, std::move(actors));
        Prepare(0x100);
    }

    MapSession& Session(std::uint32_t id = 0x100)
    {
        auto* session = runtime.Sessions().GetSession(id);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session;
    }

    void Prepare(std::uint32_t id)
    {
        auto& session             = Session(id);
        session.currentEventOwner = actorId;
        session.currentEventName  = "talkDefault";
        session.currentEventType  = 1;
        session.streamedActorIds.push_back(actorId);
    }

    std::uint32_t Quantity(std::uint32_t item, std::uint32_t id = 0x100)
    {
        std::uint32_t count = 0;
        for (const auto& row : FindCharacterItemPackage(*Session(id).character, kCharacterItemPackageNormal)->items)
        {
            if (row.itemId == item)
            {
                count += row.quantity;
            }
        }
        return count;
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface;
    ZoneRegistry                                              zones;
    FakeMapLuaRuntime                                         lua;
    SeededMapRuntime                                          runtime;
    std::uint32_t                                             actorId = 0;
};

} // namespace

TEST_CASE("Open world coffer grants its loot and consumes the key", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture;
    const auto    result = fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000);
    REQUIRE(result.error == EventRuntimeError::None);
    CHECK(fixture.Quantity(10011138) == 1);
    CHECK(fixture.Quantity(10007005) == 1);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 0);
    CHECK(SavedItemChangeCalls(fixture.dbInterface.db).size() == 2);
}

TEST_CASE("Open world coffer without a key refuses and keeps the actor", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture(false);
    const auto    result = fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000);
    REQUIRE(result.error == EventRuntimeError::None);
    CHECK_FALSE(result.clientSends.empty());
    CHECK(fixture.Quantity(10007005) == 0);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 1);
    CHECK(SavedItemChangeCalls(fixture.dbInterface.db).empty());
}

TEST_CASE("Open world coffer with a full inventory keeps the key and actor", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture(true, true);
    const auto    result = fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000);
    REQUIRE(result.error == EventRuntimeError::None);
    CHECK(HasCofferMessage(result, 60022));
    CHECK(fixture.Quantity(10011138) == 1);
    CHECK(fixture.Quantity(10007005) == 0);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 1);
    CHECK(SavedItemChangeCalls(fixture.dbInterface.db).empty());
}

TEST_CASE("Open world coffer contending players are granted only once", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture;
    PrimeSecondSession(fixture.dbInterface.db, fixture.runtime, 0x200);
    fixture.Prepare(0x200);
    // Requests run sequentially under the production map writer lock.
    const auto opened = fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000);
    REQUIRE(opened.error == EventRuntimeError::None);
    CHECK(RemovesCoffer(opened.clientSends, fixture.actorId));
    CHECK(RemovesCoffer(fixture.runtime.DrainPendingSessionSends(0x200), fixture.actorId));
    CHECK(std::find(fixture.Session().streamedActorIds.begin(), fixture.Session().streamedActorIds.end(), fixture.actorId) == fixture.Session().streamedActorIds.end());
    CHECK(std::find(fixture.Session(0x200).streamedActorIds.begin(), fixture.Session(0x200).streamedActorIds.end(), fixture.actorId) == fixture.Session(0x200).streamedActorIds.end());
    const auto lost = fixture.runtime.OpenWorldCoffer(0x200, fixture.actorId, 1000);
    REQUIRE(lost.error == EventRuntimeError::None);
    CHECK(HasCofferMessage(lost, 25084));
    CHECK(fixture.Quantity(10011138) == 1);
    CHECK(fixture.Quantity(10007005) == 1);
    CHECK(fixture.Quantity(10011138, 0x200) == 2);
    CHECK(fixture.Quantity(10007005, 0x200) == 0);
    CHECK(SavedItemChangeCalls(fixture.dbInterface.db).size() == 2);
}

TEST_CASE("Open world coffer sends one obtain notice per gain", "[map][coffer][open-world-coffer]")
{
    // One item gain, plus one gil gain when the coffer pays gil.
    const bool    withGil = GENERATE(false, true);
    CofferFixture fixture(true, false, false, withGil);
    const auto    result = fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000);
    REQUIRE(result.error == EventRuntimeError::None);
    REQUIRE(fixture.Quantity(10007005) == 1);
    const std::size_t gains = withGil ? 2 : 1;
    CHECK(CountObtainNotices(result.clientSends) == gains);
    CHECK(CountObtainNotices(fixture.runtime.DrainPendingSessionSends(0x100)) == 0);
    fixture.runtime.TickMobs(1000);
    fixture.runtime.TickWorld(1000);
    fixture.runtime.TickWorld(2000);
    CHECK(CountObtainNotices(fixture.runtime.DrainPendingSessionSends(0x100)) == 0);
    CHECK(fixture.Quantity(10011138) == 1);
}

TEST_CASE("Open world coffer crystals keep the coffer obtain line", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture(true, false, false, false, true);
    const auto    result = fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000);
    REQUIRE(result.error == EventRuntimeError::None);
    CHECK(CountObtainNotices(result.clientSends) == 1);
    CHECK_FALSE(HasCofferMessage(result, 25047));
}

TEST_CASE("Open world coffer sends one notice when a lost save reply reconciles", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture(true, false, false, true);
    fixture.dbInterface.db.onNextCommit([]()
                                        {
                                        },
                                        true);
    const auto opened = fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000);
    REQUIRE(opened.error == EventRuntimeError::None);
    REQUIRE(fixture.runtime.PendingNormalLootCount() == 1);
    CHECK(CountObtainNotices(opened.clientSends) == 0);
    std::size_t notices = CountObtainNotices(fixture.runtime.DrainPendingSessionSends(0x100));
    fixture.runtime.TickMobs(1000);
    fixture.runtime.TickWorld(1000);
    notices += CountObtainNotices(fixture.runtime.DrainPendingSessionSends(0x100));
    fixture.runtime.TickMobs(2000);
    fixture.runtime.TickWorld(2000);
    notices += CountObtainNotices(fixture.runtime.DrainPendingSessionSends(0x100));
    REQUIRE(fixture.runtime.PendingNormalLootCount() == 0);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 0);
    CHECK(fixture.Quantity(10007005) == 1);
    CHECK(notices == 2);
}

TEST_CASE("Open world coffer refills at the same post after its timer", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture;
    fixture.Session().character->position.x = -6;
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000).error == EventRuntimeError::None);
    REQUIRE(fixture.Quantity(10007005) == 1);
    fixture.runtime.TickWorld(2999);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 0);
    fixture.runtime.TickWorld(3000);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 1);
    REQUIRE(std::find(fixture.Session().streamedActorIds.begin(), fixture.Session().streamedActorIds.end(), fixture.actorId) != fixture.Session().streamedActorIds.end());
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 3000).error == EventRuntimeError::None);
    CHECK(fixture.Quantity(10007005) == 2);
    CHECK(fixture.Quantity(10011138) == 0);
}

TEST_CASE("Open world coffer respawn survives a clock rollback", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture;
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 10000).error == EventRuntimeError::None);
    REQUIRE(fixture.runtime.ForcedInstanceActorSpawnCount() == 0);
    fixture.runtime.TickWorld(1000);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 0);
    fixture.runtime.TickWorld(3000);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 1);
}

TEST_CASE("Open world coffer failed save keeps the key and actor", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture;
    fixture.dbInterface.db.onFailureOnce(std::string(kInsertCharacterInventoryItemSql), 1);
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000).error == EventRuntimeError::None);
    CHECK(fixture.Quantity(10011138) == 2);
    CHECK(fixture.Quantity(10007005) == 0);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 1);
    CHECK(fixture.runtime.PendingNormalLootCount() == 0);
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1001).error == EventRuntimeError::None);
    CHECK(fixture.Quantity(10011138) == 1);
    CHECK(fixture.Quantity(10007005) == 1);
    CHECK(fixture.runtime.PendingNormalLootCount() == 0);
}

TEST_CASE("Open world coffer recovers a lost save reply without a second grant", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture;
    fixture.dbInterface.db.onNextCommit([]()
                                        {
                                        },
                                        true);
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000).error == EventRuntimeError::None);
    REQUIRE(fixture.runtime.PendingNormalLootCount() == 1);
    CHECK(fixture.Quantity(10011138) == 2);
    CHECK(fixture.Quantity(10007005) == 0);
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000).error == EventRuntimeError::None);
    fixture.runtime.TickMobs(1000);
    fixture.runtime.TickWorld(1000);
    CHECK(fixture.runtime.PendingNormalLootCount() == 0);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 0);
    CHECK(fixture.Quantity(10011138) == 1);
    CHECK(fixture.Quantity(10007005) == 1);
    CHECK(SavedItemChangeCalls(fixture.dbInterface.db).size() == 2);
}

TEST_CASE("Open world coffer pre-issue conflict releases the loot hold", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture;
    auto*         normal           = FindCharacterItemPackage(*fixture.Session().character, kCharacterItemPackageNormal);
    normal->items.front().quantity = 3; // Stale projection disagrees with the fenced before state.
    const auto refused             = fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000);
    REQUIRE(refused.error == EventRuntimeError::None);
    CHECK(HasCofferMessage(refused, 25084));
    CHECK(fixture.runtime.PendingNormalLootCount() == 0);
    CHECK_FALSE(fixture.Session().normalLootInventoryUnknown);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 1);
    CHECK(SavedItemChangeCalls(fixture.dbInterface.db).empty());
    normal->items.front().quantity = 2;
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1001).error == EventRuntimeError::None);
    CHECK(fixture.Quantity(10011138) == 1);
    CHECK(fixture.Quantity(10007005) == 1);
}

TEST_CASE("Open world coffer filters a held unique item before the roll", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture(true, false, true);
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000).error == EventRuntimeError::None);
    CHECK(fixture.Quantity(10011138) == 1);
    CHECK(fixture.Quantity(10007005) == 1);
    CHECK(fixture.Quantity(3020403) == 1);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 0);
}

TEST_CASE("Open world coffer refusals preserve the inventory", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture;
    std::uint16_t message = 25084;
    SECTION("distance")
    {
        fixture.Session().character->position.x = 6.01;
        message                                 = 25081;
    }
    SECTION("private area")
    {
        fixture.Session().character->currentPrivateArea = "PrivateTest";
    }
    SECTION("unstreamed actor")
    {
        fixture.Session().streamedActorIds.clear();
    }
    SECTION("wrong key")
    {
        FindCharacterItemPackage(*fixture.Session().character, kCharacterItemPackageNormal)->items.front().itemId = 10011139;
    }
    SECTION("active trade")
    {
        fixture.Session().activeTradeTransaction.emplace();
    }
    SECTION("bazaar key")
    {
        FindCharacterItemPackage(*fixture.Session().character, kCharacterItemPackageNormal)->items.front().dealing.emplace();
    }
    const auto refused = fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000);
    REQUIRE(refused.error == EventRuntimeError::None);
    CHECK(HasCofferMessage(refused, message));
    CHECK(fixture.Quantity(10007005) == 0);
    CHECK(fixture.runtime.PendingNormalLootCount() == 0);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 1);
    CHECK(SavedItemChangeCalls(fixture.dbInterface.db).empty());
}

TEST_CASE("Open world coffer disconnect recovers a lost save reply", "[map][coffer][open-world-coffer]")
{
    CofferFixture fixture;
    fixture.dbInterface.db.onNextCommit([]
                                        {
                                        },
                                        true);
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000).error == EventRuntimeError::None);
    REQUIRE(fixture.runtime.PendingNormalLootCount() == 1);
    REQUIRE(fixture.runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }).error == MapRuntimeError::None);
    fixture.runtime.TickMobs(1000);
    fixture.runtime.TickWorld(1000);
    CHECK(fixture.runtime.PendingNormalLootCount() == 0);
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 0);
    REQUIRE(LoginHarnessPlayer(fixture.runtime, 0x100));
    CHECK(fixture.Quantity(10011138) == 1);
    CHECK(fixture.Quantity(10007005) == 1);
    CHECK(SavedItemChangeCalls(fixture.dbInterface.db).size() == 2);
}

TEST_CASE("Open world coffer Lua despawn removes the post", "[map][coffer][open-world-coffer]")
{
    CofferFixture       fixture;
    MapLuaRuntimeAction despawn;
    despawn.kind    = MapLuaRuntimeActionKind::WorldManagerDespawnActor;
    despawn.actorId = fixture.actorId;
    MapLuaRuntimeAction end;
    end.kind                        = MapLuaRuntimeActionKind::EndEvent;
    fixture.lua.eventRuntimeActions = { despawn, end };
    const auto event                = BuildEventStartPacket(0x100, 0x100, fixture.actorId, 0, 0, 2, "talkDefault", { 0x0F });
    REQUIRE(event);
    const auto despawned = ProcessClientPacket(fixture.runtime, *event);
    REQUIRE(despawned.Succeeded());
    CHECK(RemovesCoffer(despawned.clientSends, fixture.actorId));
    CHECK(fixture.runtime.ForcedInstanceActorSpawnCount() == 0);
    fixture.Prepare(0x100);
    REQUIRE(fixture.runtime.OpenWorldCoffer(0x100, fixture.actorId, 1000).error == EventRuntimeError::None);
    CHECK(fixture.Quantity(10011138) == 2);
    CHECK(fixture.Quantity(10007005) == 0);
    CHECK(SavedItemChangeCalls(fixture.dbInterface.db).empty());
}

TEST_CASE("Open world coffer data rejects a bad entry", "[map][coffer][open-world-coffer]")
{
    MapLuaItemEntry key;
    key.itemId   = 10011138;
    key.category = "Normal/StandardItem";
    MapLuaItemEntry loot;
    loot.itemId   = 10007005;
    loot.category = "Normal/StandardItem";
    const std::array  items{ key, loot };
    const std::string valid =
        "coffers:\n"
        "  - id: test\n"
        "    name: Treasure Coffer\n"
        "    zone: 174\n"
        "    key_item: 10011138\n"
        "    respawn_seconds: 2\n"
        "    positions:\n"
        "      - {x: 0, y: 0, z: 0, rotation: 0, weight: 1}\n"
        "    loot:\n"
        "      - {item: 10007005, quantity: 1, weight: 1}\n";
    REQUIRE(data::ParseOpenWorldCoffers(valid, items).size() == 1);
    SECTION("unknown loot item")
    {
        auto bad = valid;
        bad.replace(bad.find("item: 10007005"), 14, "item: 99999999");
        CHECK_THROWS(data::ParseOpenWorldCoffers(bad, items));
    }
    SECTION("no physical post")
    {
        auto       bad   = valid;
        const auto start = bad.find("      - {x: 0");
        bad.erase(start, bad.find('\n', start) - start + 1);
        CHECK_THROWS(data::ParseOpenWorldCoffers(bad, items));
    }
    SECTION("zero loot weight")
    {
        auto bad = valid;
        bad.replace(bad.rfind("weight: 1"), 9, "weight: 0");
        CHECK_THROWS(data::ParseOpenWorldCoffers(bad, items));
    }
}

TEST_CASE("Open world coffer real Lua key prompt gates the opening on confirmation", "[map][coffer][lua][open-world-coffer]")
{
    bool hasKey  = true;
    bool abort   = false;
    bool stale   = false;
    bool loseKey = false;
    bool opens   = false;
    auto reply   = LuaNumberTail(1);
    SECTION("Yes opens once")
    {
        opens = true;
    }
    SECTION("No ends without opening")
    {
        reply = LuaNumberTail(2);
    }
    SECTION("empty reply ends without opening")
    {
        reply = { 0x0F };
    }
    SECTION("Boolean true is not numeric Yes")
    {
        reply = { 0x03, 0x0F };
    }
    SECTION("missing key refuses without prompting")
    {
        hasKey = false;
    }
    SECTION("aborted wait ignores late Yes")
    {
        abort = true;
    }
    SECTION("mismatched wait ends without resuming Yes")
    {
        stale = true;
    }
    SECTION("key lost during prompt refuses Yes")
    {
        loseKey = true;
    }
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(CofferCharacter(hasKey, false));
    bahamut::lua::LuaHost                                     host(std::filesystem::current_path() / "scripts");
    auto                                                      zones = MakeZoneRegistry();
    data::OpenWorldCoffer                                     definition;
    definition.id                 = "test";
    definition.name               = "Treasure Coffer";
    definition.zoneId             = 23001;
    definition.keyItemId          = 10011138;
    definition.respawnSeconds     = 2;
    definition.loot               = { { 10007005, 1, 1 } };
    definition.positions          = { { { 0, 0, 0, 0 }, 1 } };
    const auto             actors = data::BuildOpenWorldCofferActors(std::span{ &definition, 1 }, zones, {}, {}, CofferConditions());
    const auto&            actor  = actors.front();
    MapLuaStaticActorEntry entry;
    entry.isOpenWorldCoffer        = true;
    entry.actorId                  = actor.actorId;
    entry.actorName                = actor.uniqueId;
    entry.actorClassId             = actor.actorClassId;
    entry.classPath                = actor.classPath;
    entry.className                = actor.className;
    entry.openWorldCofferKeyItemId = definition.keyItemId;
    const auto        staticData   = bahamut::test::ProductionMapStaticData();
    LuaHostMapRuntime lua(host, {}, { entry }, staticData->items);
    SeededMapRuntime  runtime(zones, lua);
    runtime.SetOpenWorldCoffers({ definition }, actors);
    REQUIRE(LoginHarnessPlayer(runtime, 0x100));
    REQUIRE(RegisterZonePlayer(runtime, zones, 0x100, 23001));
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session);
    session->streamedActorIds.push_back(actor.actorId);
    const auto savesBefore = SavedItemChangeCalls(dbInterface.db).size();
    const auto event       = BuildEventStartPacket(0x100, 0x100, actor.actorId, 0, 0, 2, "talkDefault", { 0x0F });
    REQUIRE(event);
    const auto started = ProcessClientPacket(runtime, *event);
    INFO(started.luaRuntimeStatus.message);
    REQUIRE(started.Succeeded());
    CHECK_FALSE(RemovesCoffer(started.clientSends, actor.actorId));
    CHECK(SavedItemChangeCalls(dbInterface.db).size() == savesBefore);
    const auto prompt = std::find_if(started.clientSends.begin(), started.clientSends.end(), [](const auto& packet)
                                     {
                                         return HasOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction);
                                     });
    if (!hasKey)
    {
        CHECK(prompt == started.clientSends.end());
        EventRuntimeResult refusal;
        refusal.clientSends = started.clientSends;
        CHECK(HasCofferMessage(refusal, 25084));
    }
    else
    {
        REQUIRE(prompt != started.clientSends.end());
        CHECK(ReadUInt32At(prompt->payload, 0) == 0x100);
        CHECK(ReadUInt32At(prompt->payload, 4) == actor.actorId);
        CHECK(prompt->header.targetId == 0x100);
        CHECK(PayloadMatchesString(*prompt, 9, "talkDefault"));
        CHECK(PayloadMatchesString(*prompt, 0x29, "askUseKey"));
        auto arguments = LuaNumberTail(static_cast<std::int32_t>(definition.keyItemId));
        arguments.pop_back();
        const auto quantity = LuaNumberTail(1);
        arguments.insert(arguments.end(), quantity.begin(), quantity.end());
        REQUIRE(prompt->payload.size() >= 0x49 + arguments.size());
        CHECK(std::equal(arguments.begin(), arguments.end(), prompt->payload.begin() + 0x49));
        REQUIRE(session->eventCoroutineWait);
        if (abort)
        {
            REQUIRE(runtime.EndCurrentEvent(0x100).Succeeded());
        }
        if (stale)
        {
            session->eventCoroutineWait->eventName = "staleTalk";
        }
        if (loseKey)
        {
            FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal)->items.clear();
        }
        const auto update = BuildEventUpdatePacket(0x100, actor.actorId, 0, 0, 0, 2, reply);
        REQUIRE(update);
        const auto finished = ProcessClientPacket(runtime, *update);
        INFO(finished.luaRuntimeStatus.message);
        REQUIRE(finished.error == MapRuntimeError::None);
        CHECK(RemovesCoffer(finished.clientSends, actor.actorId) == opens);
        if (!abort)
        {
            CHECK(std::any_of(finished.clientSends.begin(), finished.clientSends.end(), [](const auto& packet)
                              {
                                  return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                              }));
        }
        if (loseKey)
        {
            EventRuntimeResult refusal;
            refusal.clientSends = finished.clientSends;
            CHECK(HasCofferMessage(refusal, 25084));
        }
        const auto duplicate = ProcessClientPacket(runtime, *update);
        CHECK(duplicate.error == MapRuntimeError::None);
        CHECK_FALSE(RemovesCoffer(duplicate.clientSends, actor.actorId));
    }
    if (!hasKey)
    {
        CHECK(std::any_of(started.clientSends.begin(), started.clientSends.end(), [](const auto& packet)
                          {
                              return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                          }));
    }
    CHECK(session->currentEventOwner == 0);
    CHECK_FALSE(session->eventCoroutineWait);
    const auto* normal = FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal);
    REQUIRE(normal);
    const auto quantity = [&](std::uint32_t item)
    {
        std::uint32_t count = 0;
        for (const auto& row : normal->items)
        {
            if (row.itemId == item)
            {
                count += row.quantity;
            }
        }
        return count;
    };
    const auto expectedKeys = loseKey || !hasKey ? 0U : 2U - static_cast<unsigned>(opens);
    CHECK(quantity(10011138) == expectedKeys);
    CHECK(quantity(10007005) == (opens ? 1U : 0U));
    CHECK(runtime.PendingNormalLootCount() == 0);
    CHECK(SavedItemChangeCalls(dbInterface.db).size() == savesBefore + (opens ? 2U : 0U));
}

TEST_CASE("Open world coffer projection preserves the actor registration", "[map][coffer][open-world-coffer]")
{
    const auto staticData = bahamut::test::ProductionMapStaticData();
    CHECK(staticData->population.actorClasses.at(data::kOpenWorldCofferActorClassId).classPath == "/Chara/Npc/Object/GuildleveBonusTreasureBox");
    auto                  zones = MakeZoneRegistry();
    data::OpenWorldCoffer definition;
    definition.id        = "test";
    definition.name      = "Treasure Coffer";
    definition.zoneId    = 23001;
    definition.positions = { { { 0, 0, 0, 0 }, 1 } };
    ScriptActorSpawnDefinition existing;
    existing.actorId  = MakeNpcActorId(definition.zoneId, kAreaMasterActorNumber + 1);
    const auto actors = data::BuildOpenWorldCofferActors(std::span{ &definition, 1 }, zones, std::span{ &existing, 1 }, {}, CofferConditions());
    REQUIRE(actors.size() == 1);
    CHECK(actors[0].actorNumber == kAreaMasterActorNumber + 2);
    CHECK(actors[0].actorId != MakeAreaMasterActorId(definition.zoneId));
    CHECK(actors[0].actorClassId == 1200161);
    CHECK(actors[0].classPath == "/chara/npc/object/treasurebox/PublicTreasureBox");
    CHECK(actors[0].className == "PublicTreasureBox");
    std::vector<std::uint8_t> expected{ 0x02 };
    expected.insert(expected.end(), actors[0].classPath.begin(), actors[0].classPath.end());
    // Path NUL, five native false controls, C, two false gates, two zero counts, END.
    expected.insert(expected.end(), { 0x00, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x00, 0x12, 0x50, 0x21, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0F });
    CHECK(actors[0].encodedInitParams == expected);
    const auto plan = BuildScriptActorSpawnAndInitPlan(actors[0]);
    REQUIRE(plan.Succeeded());
    const auto registration = std::find_if(plan.entries.begin(), plan.entries.end(), [](const auto& row)
                                           {
                                               return row.kind == ScriptActorSpawnEntryKind::ActorInstantiatePacket;
                                           });
    REQUIRE(registration != plan.entries.end());
    REQUIRE(registration->packet);
    CHECK(PayloadMatchesString(*registration->packet, 0x24, "PublicTreasureBox"));
    REQUIRE(registration->packet->payload.size() >= 0x44 + expected.size());
    CHECK(std::equal(expected.begin(), expected.end(), registration->packet->payload.begin() + 0x44));
    REQUIRE(actors[0].eventConditions);
    CHECK(actors[0].eventConditions->talkEventConditions.size() == 1);
    CHECK(actors[0].eventConditions->talkEventConditions.front().conditionName == "talkDefault");
    CHECK(actors[0].eventConditions->noticeEventConditions.size() == 1);
    CHECK(actors[0].actorNumber < 3000);
}

TEST_CASE("Guildleve bonus template only opens the Guildleve chest", "[map][coffer][lua][open-world-coffer]")
{
    bahamut::lua::LuaHost  host(std::filesystem::current_path() / "scripts");
    MapLuaStaticActorEntry entry;
    entry.actorId      = MakeNpcActorId(23001, kAreaMasterActorNumber + 1);
    entry.actorName    = "guildleve_bonus_chest";
    entry.actorClassId = data::kOpenWorldCofferActorClassId;
    entry.classPath    = "/chara/npc/object/GuildleveBonusTreasureBox";
    entry.className    = "GuildleveBonusTreasureBox";
    // Even a coffer registration must not make this template call openWorldCoffer.
    entry.isOpenWorldCoffer = true;
    LuaHostMapRuntime lua(host, {}, { entry });
    unsigned          guildleveCalls = 0;
    lua.SetGuildleveRewardHandler([&](std::uint32_t actorId, std::string_view method, std::span<const bahamut::lua::LuaHandleValue> arguments) -> std::optional<bahamut::lua::LuaHandleValue>
                                  {
                                      CHECK(actorId == 0x100);
                                      CHECK(method == "openGuildleveBonusChest");
                                      CHECK(arguments.empty());
                                      ++guildleveCalls;
                                      return bahamut::lua::LuaHandleValue(1.0 /* GuildleveBonusChestOpenResult::Full */);
                                  });
    MapSession session;
    session.sessionId             = 0x100;
    session.character             = MakeCharacter();
    session.zoneId                = 23001;
    session.currentEventOwner     = entry.actorId;
    session.currentEventType      = 2;
    session.currentEventName      = "talkDefault";
    session.currentEventLuaParams = { 0x0F };
    const auto status             = lua.CallEventStartedHook(session, 23001, "sea0Field01");
    INFO(status.message);
    REQUIRE(status.Succeeded());
    CHECK(guildleveCalls == 1);
    REQUIRE(status.runtimeActions.size() == 2);
    CHECK(status.runtimeActions[0].kind == MapLuaRuntimeActionKind::SendGameMessage);
    CHECK(status.runtimeActions[1].kind == MapLuaRuntimeActionKind::EndEvent);
}

TEST_CASE("Open world coffer allocator throws when no actor number remains below the ambient mob range", "[map][coffer][open-world-coffer]")
{
    const auto            zones = MakeZoneRegistry();
    data::OpenWorldCoffer definition;
    definition.id        = "test";
    definition.zoneId    = 23001;
    definition.positions = { { { 0, 0, 0, 0 }, 1 } };
    std::vector<ScriptActorSpawnDefinition> occupied;
    for (std::uint32_t number = kAreaMasterActorNumber + 1; number < 3000; ++number)
    {
        ScriptActorSpawnDefinition actor;
        actor.actorId = MakeNpcActorId(23001, number);
        occupied.push_back(actor);
    }
    CHECK_THROWS(data::BuildOpenWorldCofferActors(std::span{ &definition, 1 }, zones, occupied, {}));
}
