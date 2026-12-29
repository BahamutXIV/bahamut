#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/script/script_actor_lookup.h"
#include "actor/system_actor_spawn.h"
#include "common/db/fake_database.h"
#include "gathering/node_selection.h"
#include "harness/require.h"
#include "lua/activity_catalog.h"
#include "lua/fishing_catalog.h"
#include "lua/gathering_actor_spawn.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "zone/zone_registry.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

constexpr std::string_view kNodeEventConditions =
    R"({"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":6,"unknown2":0,"conditionName":"pushCommand"},{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}],"pushWithCircleEventConditions":[{"radius":"3.0","height":"30.0","outwards":"false","silent":"true","conditionName":"pushCommandIn"},{"radius":"3.0","height":"30.0","outwards":"true","silent":"true","conditionName":"pushCommandOut"}]})";

const std::vector<std::uint32_t> kGatheringActorClassIds = {
    bahamut::map::gathering::kActorMine,
    bahamut::map::gathering::kActorQuarry,
    bahamut::map::gathering::kActorLog,
    bahamut::map::gathering::kActorHarvest,
    bahamut::map::gathering::kActorFish,
    bahamut::map::gathering::kActorSpearfish,
};

// sql/actor_push_commands.sql, actor classes 1200052-1200057.
constexpr std::array<std::uint16_t, 6> kGatheringPushCommands = {
    20001, 20005, 20002, 20006, 20003, 20007
};

std::vector<Row> MakeGatheringActorClassRows(std::size_t count = 6)
{
    std::vector<Row> rows;
    for (std::size_t index = 0; index < count; ++index)
    {
        rows.push_back({ static_cast<std::int64_t>(kGatheringActorClassIds[index]),
                         Cell{ std::string("/Chara/Npc/Object/MiningPoint") },
                         std::int64_t{ 3 },
                         std::int64_t{ 0 },
                         Cell{ std::string(kNodeEventConditions) },
                         static_cast<std::int64_t>(kGatheringPushCommands[index]),
                         std::int64_t{ 0 },
                         std::int64_t{ 6 } });
    }
    return rows;
}

void TestLoadsStockGatheringActorConditions()
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        { "id", "class_path", "property_flags", "display_name_id", "event_conditions", "push_command", "push_command_sub", "push_command_priority" },
        MakeGatheringActorClassRows());

    bahamut::map::QueryGatheringActorClasses        query;
    const bahamut::map::GatheringActorClassesResult result = query.GetActorClasses();

    const auto mining = std::find_if(
        result.classes.begin(), result.classes.end(), [](const auto& actorClass)
        {
            return actorClass.actorClassId == bahamut::map::gathering::kActorMine;
        });
    BAHAMUT_REQUIRE(result.Succeeded(), "gathering actor class query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "gathering actor classes should query once");
    BAHAMUT_REQUIRE(fake.db.calls[0].query.find("FROM actor_class") != std::string::npos, "gathering actor classes should come from actor_class");
    CHECK(fake.db.calls[0].query.find("LEFT JOIN actor_push_commands") != std::string::npos);
    for (std::size_t index = 0; index < result.classes.size(); ++index)
    {
        CHECK(result.classes[index].pushCommand == kGatheringPushCommands[index]);
        CHECK(result.classes[index].pushCommandSub == 0);
        CHECK(result.classes[index].pushCommandPriority == 6);
    }
    BAHAMUT_REQUIRE(mining != result.classes.end(), "mining actor class should be present");
    BAHAMUT_REQUIRE((mining->eventConditions.noticeEventConditions.size() == 2 && mining->eventConditions.noticeEventConditions[0].conditionName == "pushCommand" && mining->eventConditions.noticeEventConditions[0].unknown1 == 6 && mining->eventConditions.pushWithCircleEventConditions.size() == 2 && mining->eventConditions.pushWithCircleEventConditions[0].radius == 3.0F && mining->eventConditions.pushWithCircleEventConditions[0].height == 30.0F), "actor_class click and proximity conditions should be retained");
}

void TestActorClassQueryRejectsMissingCatalogClass()
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        { "id", "class_path", "property_flags", "display_name_id", "event_conditions", "push_command", "push_command_sub", "push_command_priority" },
        MakeGatheringActorClassRows(5));

    bahamut::map::QueryGatheringActorClasses        query;
    const bahamut::map::GatheringActorClassesResult result = query.GetActorClasses();

    BAHAMUT_REQUIRE(!result.Succeeded(), "actor class catalog missing a class should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::GatheringActorClassesError::MissingClass, "actor class catalog should identify a missing stock class");
}

bahamut::map::ZoneRegistry MakeZoneRegistry()
{
    bahamut::map::ZoneDefinition zone;
    zone.id                                               = 155;
    zone.zoneName                                         = "fst0Town01";
    zone.placeName                                        = "Gridania";
    zone.classPath                                        = "/Area/Zone/ZoneMaster";
    bahamut::map::ZoneDefinition otherZone                = zone;
    otherZone.id                                          = 206;
    otherZone.zoneName                                    = "fst0Town01a";
    const std::vector<bahamut::map::ZoneDefinition> zones = { zone, otherZone };
    return *bahamut::map::BuildZoneRegistry(zones).registry;
}

bahamut::map::gathering::GatheringPoint MakePoint(
    std::uint32_t id,
    std::string   type,
    std::uint32_t commandId,
    std::uint32_t actorClassId,
    float         x)
{
    bahamut::map::gathering::GatheringPoint point;
    point.id            = id;
    point.zoneId        = 155;
    point.placeId       = 2012;
    point.placeName     = "Bentbranch";
    point.gatheringType = std::move(type);
    point.classId       = point.gatheringType == "logging"
                              ? bahamut::map::gathering::kClassBotanist
                              : bahamut::map::gathering::kClassMiner;
    point.commandId     = commandId;
    point.grade         = 1;
    point.minLevel      = 1;
    point.posX          = x;
    point.posY          = 5.000F;
    point.posZ          = -450.000F;
    point.rot           = 0.500F;
    point.radius        = 4.0F;
    point.actorClassId  = actorClassId;
    point.itemPoolId    = id;
    point.label         = point.gatheringType;
    return point;
}

bahamut::map::GatheringActorClassesResult MakeActorClassCatalog()
{
    bahamut::map::GatheringActorClassesResult result;
    for (std::size_t index = 0; index < kGatheringActorClassIds.size(); ++index)
    {
        bahamut::map::GatheringActorClass actorClass;
        actorClass.actorClassId        = kGatheringActorClassIds[index];
        actorClass.classPath           = "/Chara/Npc/Object/MiningPoint";
        actorClass.propertyFlags       = 3;
        actorClass.displayNameId       = 0;
        actorClass.pushCommand         = kGatheringPushCommands[index];
        actorClass.pushCommandSub      = 0;
        actorClass.pushCommandPriority = 6;
        actorClass.eventConditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        actorClass.eventConditions.noticeEventConditions.push_back({ 6, 0, "pushCommand" });
        actorClass.eventConditions.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
        actorClass.eventConditions.pushWithCircleEventConditions.push_back(
            { "pushCommandIn", 3.0F, false, true, true, 30.0F });
        actorClass.eventConditions.pushWithCircleEventConditions.push_back(
            { "pushCommandOut", 3.0F, true, true, true, 30.0F });
        result.classes.push_back(std::move(actorClass));
    }
    return result;
}

void TestGatheringSpawnAppendsAfterExistingActorNumbers()
{
    const bahamut::map::ZoneRegistry            zones = MakeZoneRegistry();
    std::vector<bahamut::map::ScriptActorSpawn> sourceActors;
    bahamut::map::ScriptActorSpawn              publicActor;
    publicActor.spawnId      = 1;
    publicActor.actorClassId = 1000458;
    publicActor.uniqueId     = "quest_actor";
    publicActor.zoneId       = 155;
    publicActor.classPath    = "/Chara/Npc/Populace/PopulaceStandard";
    publicActor.className    = "PopulaceStandard";
    sourceActors.push_back(publicActor);

    bahamut::map::ScriptActorSpawn privateActor = publicActor;
    privateActor.spawnId                        = 2;
    privateActor.uniqueId                       = "private_actor";
    privateActor.privateAreaName                = "GridaniaOpening";
    sourceActors.push_back(privateActor);
    const bahamut::map::ScriptActorLookupBuildResult existing =
        bahamut::map::BuildScriptActorLookup(sourceActors, zones);

    std::vector<bahamut::map::gathering::GatheringPoint> points = {
        MakePoint(10, "mining", bahamut::map::gathering::kCommandMine, bahamut::map::gathering::kActorMine, 400.0F),
        MakePoint(11, "logging", bahamut::map::gathering::kCommandLog, bahamut::map::gathering::kActorLog, 390.0F),
        MakePoint(12, "mining", bahamut::map::gathering::kCommandMine, bahamut::map::gathering::kActorMine, 380.0F),
        MakePoint(13, "spearfishing", bahamut::map::gathering::kCommandSpearfish, bahamut::map::gathering::kActorSpearfish, 370.0F),
        MakePoint(14, "mining", bahamut::map::gathering::kCommandMine, bahamut::map::gathering::kActorMine, 400.0F)
    };
    points[2].zoneId                  = 999;
    points[3].classId                 = bahamut::map::gathering::kClassFisher;
    points[4].zoneId                  = 206;
    auto privatePoint                 = points.front();
    privatePoint.id                   = 15;
    privatePoint.guildlevePrivateOnly = true;
    points.push_back(privatePoint);
    points[0].hidden        = true;
    points[1].requiresTruth = true;
    std::vector<bahamut::map::gathering::LandGatheringPool>      pools;
    std::vector<bahamut::map::gathering::LandGatheringPoolEntry> entries;
    for (const auto& point : points)
    {
        if (point.gatheringType == "spearfishing")
        {
            continue;
        }
        pools.push_back({ point.itemPoolId, point.placeId, static_cast<std::uint16_t>(point.commandId), point.gatheringType, 1, point.label });
        entries.push_back({ point.itemPoolId, 1000001, "Seedling", 1, 1, 1, std::nullopt });
    }
    pools.push_back({ points[3].itemPoolId,
                      points[3].placeId,
                      bahamut::map::gathering::kCommandQuarry,
                      "quarrying",
                      1,
                      "colliding land pool" });
    entries.push_back({ points[3].itemPoolId, 1000001, "Seedling", 1, 1, 1, std::nullopt });
    const bahamut::map::GatheringCatalog catalog(
        std::move(points), std::move(pools), std::move(entries));

    const bahamut::map::FishingCatalog fishingCatalog(
        { { 13, 2012, "spearfishing", 1, "neutral", "Spear pool" } },
        { { 13, 2001, 1, 0, 10, std::nullopt, 1, 1 } },
        { { 1, 155, 2012, "Test Coast", 1, 1, 0.0F, 0.0F, 0, 13, "neutral" } },
        {});

    std::vector<bahamut::map::MapBattleNpcAppearanceEntry> appearances;
    for (const std::uint32_t classId : kGatheringActorClassIds)
    {
        bahamut::map::MapBattleNpcAppearanceEntry appearance;
        appearance.actorClassId       = classId;
        appearance.appearance.baseId  = 20966;
        appearance.appearance.modelId = 20966;
        appearances.push_back(appearance);
    }

    auto actorClasses = MakeActorClassCatalog();
    // A nonzero fixture subcommand detects dropped projection of that field.
    actorClasses.classes[0].pushCommandSub = 20002;
    const bahamut::map::GatheringActorSpawnResult gatheringSpawn =
        bahamut::map::BuildGatheringActorSpawn(
            catalog, fishingCatalog, zones, existing.lookup, actorClasses, appearances);
    const auto* originalPublic  = existing.lookup.FindByUniqueId("quest_actor");
    const auto* originalPrivate = existing.lookup.FindByUniqueId("private_actor");
    BAHAMUT_REQUIRE(existing.Succeeded(), "existing script actor lookup should build");
    BAHAMUT_REQUIRE(gatheringSpawn.Succeeded(), "gathering actor spawn should build");
    BAHAMUT_REQUIRE(gatheringSpawn.bindings.size() == 4, "usable land and fishing points in registered zones should spawn");
    REQUIRE(gatheringSpawn.spawnDefinitions.size() == 4);
    constexpr std::array<std::uint16_t, 4> expectedPushCommands{ 20001, 20002, 20007, 20001 };
    for (std::size_t index = 0; index < gatheringSpawn.spawnDefinitions.size(); ++index)
    {
        const auto& definition = gatheringSpawn.spawnDefinitions[index];
        CHECK(definition.pushCommand == expectedPushCommands[index]);
        CHECK(definition.pushCommandSub == (index == 0 || index == 3 ? 20002U : 0U));
        CHECK(definition.pushCommandPriority == 6);
    }
    BAHAMUT_REQUIRE((originalPublic != nullptr && originalPublic->actorNumber == 2 && originalPublic->actorId == bahamut::map::MakeNpcActorId(155, 2)), "existing public script actor id should remain stable");
    BAHAMUT_REQUIRE((originalPrivate != nullptr && originalPrivate->actorNumber == 3 && originalPrivate->actorId == bahamut::map::MakeNpcActorId(155, 3)), "existing private script actor id should remain stable");
    BAHAMUT_REQUIRE((gatheringSpawn.bindings[0].pointId == 10 && gatheringSpawn.bindings[0].actorId == bahamut::map::MakeNpcActorId(155, 4) && gatheringSpawn.bindings[0].hidden && !gatheringSpawn.bindings[0].requiresTruth && gatheringSpawn.bindings[1].pointId == 11 && gatheringSpawn.bindings[1].actorId == bahamut::map::MakeNpcActorId(155, 5) && !gatheringSpawn.bindings[1].hidden && gatheringSpawn.bindings[1].requiresTruth), "node bindings should append after existing actors and retain visibility metadata");
    BAHAMUT_REQUIRE((gatheringSpawn.bindings[2].pointId == 13 && gatheringSpawn.bindings[2].actorId == bahamut::map::MakeNpcActorId(155, 6)), "spearfishing replay should resolve its pool from the fishing catalog despite an ID collision");
    BAHAMUT_REQUIRE((gatheringSpawn.bindings[3].pointId == 14 && gatheringSpawn.bindings[3].actorId == 0x46700002 && gatheringSpawn.bindings[3].actorId != bahamut::map::MakeAreaMasterActorId(206)), "a gathering-only zone should reserve the AreaMaster slot");
    BAHAMUT_REQUIRE((gatheringSpawn.scriptActors[0].actorId == gatheringSpawn.bindings[0].actorId && gatheringSpawn.scriptActors[1].actorId == gatheringSpawn.bindings[1].actorId && gatheringSpawn.spawnDefinitions[0].actorId == gatheringSpawn.bindings[0].actorId && gatheringSpawn.spawnDefinitions[1].actorId == gatheringSpawn.bindings[1].actorId), "Lua actor lookup and replay must share runtime actor ids");
    BAHAMUT_REQUIRE((gatheringSpawn.spawnDefinitions[0].eventConditions.has_value() && gatheringSpawn.spawnDefinitions[0].eventConditions->noticeEventConditions[0].conditionName == "pushCommand" && gatheringSpawn.spawnDefinitions[0].eventConditions->pushWithCircleEventConditions.size() == 2), "node replay should keep actor_class click and push conditions");
}

void TestLuaRuntimeExposesCatalogSnapshotsAndNodeBindings()
{
    bahamut::lua::LuaHost host(std::filesystem::path("scripts"));
    const auto            catalogs = bahamut::map::LoadActivityCatalogs();
    REQUIRE(catalogs.Succeeded());
    auto                                                              gathering = catalogs.gathering;
    auto                                                              fishing   = catalogs.fishing;
    const std::vector<bahamut::map::MapLuaGatheringPointActorBinding> bindings  = {
        { bahamut::map::MakeNpcActorId(155, 3), 10, 155 }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        gathering,
        fishing,
        bindings);
    const bahamut::map::IMapLuaRuntime& api = runtime;

    const auto exposedBindings = api.GatheringPointActorBindings();
    BAHAMUT_REQUIRE(api.GetGatheringCatalog() == gathering, "gathering snapshot should be exposed");
    BAHAMUT_REQUIRE(api.GetFishingCatalog() == fishing, "fishing snapshot should be exposed");
    BAHAMUT_REQUIRE((exposedBindings.size() == 1 && exposedBindings[0].actorId == bindings[0].actorId && exposedBindings[0].pointId == bindings[0].pointId), "runtime should expose the actor-to-point binding");
}

} // namespace

TEST_CASE("Gathering actor spawn loads conditions and exposes catalog snapshots and node bindings", "[map][gathering-actor-spawn]")
{
    TestLoadsStockGatheringActorConditions();
    TestActorClassQueryRejectsMissingCatalogClass();
    TestGatheringSpawnAppendsAfterExistingActorNumbers();
    TestLuaRuntimeExposesCatalogSnapshotsAndNodeBindings();
}

TEST_CASE("normal node selection uses fair groups spacing and cached player zones", "[map][gathering][gathering-actor-spawn]")
{
    using namespace bahamut::map::gathering;
    const NodeSelectionPolicy   policy{ 48U, 20.0, 2U, true, 48U, 20.0, 600U, 600U };
    std::vector<GatheringPoint> points;
    points.reserve(242);
    for (std::uint32_t classId : { 39U, 40U })
    {
        for (std::uint32_t index = 0; index < 70; ++index)
        {
            GatheringPoint point;
            point.id            = classId * 100 + index + 1;
            point.zoneId        = 100;
            point.placeId       = 200;
            point.grade         = 1;
            point.classId       = bahamut::ClassIdFromValue(classId);
            point.gatheringType = classId == 39 ? "mining" : "logging";
            point.posX          = static_cast<float>(index * 20);
            points.push_back(point);
        }
    }
    for (std::uint32_t index = 0; index < 100; ++index)
    {
        auto point   = points.front();
        point.id     = 10000 + index;
        point.zoneId = 101;
        point.posX   = static_cast<float>(index * 20);
        points.push_back(point);
    }
    auto hidden   = points.front();
    hidden.id     = 20000;
    hidden.hidden = hidden.requiresTruth = true;
    points.push_back(hidden);
    auto privatePoint                 = points.front();
    privatePoint.id                   = 20001;
    privatePoint.guildlevePrivateOnly = true;
    points.push_back(privatePoint);
    std::vector<const GatheringPoint*> candidates;
    for (const auto& point : points)
    {
        candidates.push_back(&point);
    }
    std::uint64_t      now        = 1200;
    unsigned           clockReads = 0;
    NormalNodeSelector selector(9173, [&]
                                {
                                    ++clockReads;
                                    return now;
                                });
    const auto         initial = selector.Select(1, 100, policy, candidates);
    REQUIRE(initial.size() == 70);
    CHECK(clockReads == 1);
    unsigned                           miner    = 0;
    unsigned                           botanist = 0;
    std::vector<const GatheringPoint*> selected;
    for (const auto& point : points)
    {
        if (std::binary_search(initial.begin(), initial.end(), point.id))
        {
            CHECK_FALSE((point.hidden || point.requiresTruth || point.guildlevePrivateOnly));
            miner += point.classId == kClassMiner;
            botanist += point.classId == kClassBotanist;
            for (const auto other : selected)
            {
                CHECK(point.DistanceSquared(other->posX, other->posZ) >= 400.0);
            }
            selected.push_back(&point);
        }
    }
    CHECK(miner == 35);
    CHECK(botanist == 35);
    std::reverse(candidates.begin(), candidates.end());
    NormalNodeSelector reversed(9173, []
                                {
                                    return 1200U;
                                });
    CHECK(reversed.Select(1, 100, policy, candidates) == initial);
    now = 1800;
    CHECK(selector.Select(1, 100, policy, candidates) == initial);
    CHECK(clockReads == 1);
    CHECK(selector.Select(1, 101, policy, candidates).size() == 48);
    CHECK(clockReads == 2);
    const auto otherPlayer = selector.Select(2, 100, policy, candidates);
    CHECK(otherPlayer.size() == 70);
    CHECK(otherPlayer != initial);
    CHECK(clockReads == 3);
    selector.Remove(1, 100, initial.front());
    REQUIRE(selector.Cached(1, 100) != nullptr);
    CHECK(selector.Cached(1, 100)->size() == 69);
    CHECK_FALSE(std::binary_search(selector.Cached(1, 100)->begin(), selector.Cached(1, 100)->end(), initial.front()));
    CHECK(*selector.Cached(2, 100) == otherPlayer);
    CHECK(selector.Cached(1, 101)->size() == 48);
}

TEST_CASE("normal replacements use fresh candidates then eligible depletion order", "[map][gathering][gathering-actor-spawn]")
{
    using namespace bahamut::map::gathering;
    const NodeSelectionPolicy policy{ 48U, 20.0, 2U, true, 48U, 20.0, 600U, 600U };
    const auto                makePoint = [](std::uint32_t id, float x)
    {
        GatheringPoint point;
        point.id            = id;
        point.zoneId        = 100;
        point.placeId       = 200;
        point.classId       = kClassMiner;
        point.grade         = 1;
        point.gatheringType = "mining";
        point.posX          = x;
        return point;
    };
    SECTION("an unused same-group candidate fills exactly one vacancy")
    {
        std::vector<GatheringPoint> points;
        for (std::uint32_t id = 1; id <= 49; ++id)
        {
            points.push_back(makePoint(id, static_cast<float>(id * 20)));
        }
        std::vector<const GatheringPoint*> candidates;
        for (const auto& point : points)
        {
            candidates.push_back(&point);
        }
        unsigned           clocks = 0;
        NormalNodeSelector selector(9173, [&]
                                    {
                                        ++clocks;
                                        return 1200U;
                                    });
        const auto         initial = selector.Select(1, 100, policy, candidates);
        REQUIRE(initial.size() == 48);
        const auto unused = std::find_if(points.begin(), points.end(), [&](const auto& point)
                                         {
                                             return !std::binary_search(initial.begin(), initial.end(), point.id);
                                         });
        REQUIRE(unused != points.end());
        const auto spent = std::find_if(points.begin(), points.end(), [&](const auto& point)
                                        {
                                            return point.id == initial.front();
                                        });
        REQUIRE(spent != points.end());
        const auto otherPlayer = selector.Select(2, 100, policy, candidates);
        selector.Remove(1, 100, spent->id);
        const auto replacement = selector.ReplacementFor(1, 100, *spent, policy, candidates);
        REQUIRE(replacement == unused->id);
        CHECK(clocks == 3);
        REQUIRE(selector.ActivateReplacement(1, 100, *replacement));
        CHECK(selector.Cached(1, 100)->size() == 48);
        CHECK(*selector.Cached(2, 100) == otherPlayer);
        CHECK_FALSE(selector.ActivateReplacement(1, 100, *replacement));
    }
    SECTION("one point stays spent and two points reuse the oldest eligible depletion")
    {
        const auto                                 first  = makePoint(1, 0);
        const auto                                 second = makePoint(2, 20);
        const std::array<const GatheringPoint*, 1> one{ &first };
        NormalNodeSelector                         single(9173, []
                                                          {
                                      return 1200U;
                                                          });
        REQUIRE(single.Select(1, 100, policy, one).size() == 1);
        single.Remove(1, 100, first.id);
        CHECK_FALSE(single.ReplacementFor(1, 100, first, policy, one));
        const std::array<const GatheringPoint*, 2> two{ &first, &second };
        NormalNodeSelector                         pair(9173, []
                                                        {
                                    return 1200U;
                                                        });
        REQUIRE(pair.Select(1, 100, policy, two).size() == 2);
        pair.Remove(1, 100, first.id);
        CHECK_FALSE(pair.ReplacementFor(1, 100, first, policy, two));
        pair.Remove(1, 100, second.id);
        REQUIRE(pair.ReplacementFor(1, 100, second, policy, two) == first.id);
        REQUIRE(pair.ActivateReplacement(1, 100, first.id));
        pair.Remove(1, 100, first.id);
        REQUIRE(pair.ReplacementFor(1, 100, first, policy, two) == second.id);
    }
    SECTION("an older depletion blocked by spacing cannot fall back to the just-used point")
    {
        const std::array<GatheringPoint, 3>        points{ makePoint(1, 0), makePoint(2, 10), makePoint(3, 40) };
        const std::array<const GatheringPoint*, 3> candidates{ &points[0], &points[1], &points[2] };
        NormalNodeSelector                         selector(9173, []
                                                            {
                                        return 1200U;
                                                            });
        const auto                                 initial = selector.Select(1, 100, policy, candidates);
        REQUIRE(initial.size() == 2);
        REQUIRE(std::binary_search(initial.begin(), initial.end(), 3U));
        const auto low   = initial.front();
        const auto fresh = low == 1 ? 2U : 1U;
        selector.Remove(1, 100, low);
        REQUIRE(selector.ReplacementFor(1, 100, points[low - 1], policy, candidates) == fresh);
        REQUIRE(selector.ActivateReplacement(1, 100, fresh));
        selector.Remove(1, 100, 3);
        CHECK_FALSE(selector.ReplacementFor(1, 100, points[2], policy, candidates));
        REQUIRE(selector.Cached(1, 100)->size() == 1);
        CHECK(selector.Cached(1, 100)->front() == fresh);
    }
}

TEST_CASE("Truth filters cache buckets and depletion separately from one actor lease", "[map][gathering][gathering-actor-spawn]")
{
    using namespace bahamut::map::gathering;
    const NodeSelectionPolicy   policy{ 48U, 20.0, 2U, true, 48U, 20.0, 600U, 600U };
    std::vector<GatheringPoint> points;
    for (std::uint32_t id = 1; id <= 70; ++id)
    {
        GatheringPoint point;
        point.id            = id;
        point.zoneId        = 100;
        point.placeId       = 200;
        point.classId       = kClassMiner;
        point.grade         = 1;
        point.gatheringType = "mining";
        point.hidden        = true;
        point.posX          = static_cast<float>((id - 1) * 20);
        points.push_back(point);
    }
    auto crowded = points.front();
    crowded.id   = 71;
    crowded.posX = 10;
    points.push_back(crowded);
    auto gradeTwo  = points.front();
    gradeTwo.id    = 72;
    gradeTwo.grade = 2;
    gradeTwo.posX  = 2000;
    points.push_back(gradeTwo);
    for (std::uint32_t id = 101; id <= 150; ++id)
    {
        auto point          = points.front();
        point.id            = id;
        point.classId       = kClassBotanist;
        point.gatheringType = "logging";
        points.push_back(point);
    }
    auto normal   = points.front();
    normal.id     = 200;
    normal.hidden = false;
    points.push_back(normal);
    auto privatePoint                 = points.front();
    privatePoint.id                   = 201;
    privatePoint.guildlevePrivateOnly = true;
    points.push_back(privatePoint);
    std::vector<const GatheringPoint*> candidates;
    for (const auto& point : points)
    {
        candidates.push_back(&point);
    }
    std::uint64_t     now    = 1200;
    unsigned          clocks = 0;
    TruthNodeSelector selector(9173, [&]
                               {
                                   ++clocks;
                                   return now;
                               });
    const auto        initial = selector.Select(1, 100, "mining", 1, false, policy, candidates);
    REQUIRE(initial.size() == 48);
    CHECK(clocks == 1);
    CHECK_FALSE(std::binary_search(initial.begin(), initial.end(), 72U));
    CHECK_FALSE(std::binary_search(initial.begin(), initial.end(), 200U));
    CHECK_FALSE(std::binary_search(initial.begin(), initial.end(), 201U));
    for (const auto left : initial)
    {
        for (const auto right : initial)
        {
            if (left != right)
            {
                CHECK(points[left - 1].DistanceSquared(points[right - 1].posX, points[right - 1].posZ) >= 400.0);
            }
        }
    }
    std::reverse(candidates.begin(), candidates.end());
    TruthNodeSelector reversed(9173, []
                               {
                                   return 1200U;
                               });
    CHECK(reversed.Select(1, 100, "mining", 1, false, policy, candidates) == initial);
    const auto other = selector.Select(2, 100, "mining", 1, false, policy, candidates);
    CHECK(other != initial);
    CHECK(selector.Select(1, 100, "logging", 1, false, policy, candidates).size() == 48);
    CHECK(selector.Select(1, 100, "mining", 2, true, policy, candidates) == std::vector<std::uint32_t>{ 72U });
    CHECK(selector.Select(1, 101, "mining", 1, false, policy, candidates).empty());
    const auto pointId = initial.front();
    selector.Publish(1, 100, pointId, 9001, policy);
    REQUIRE(selector.Reveal());
    CHECK(selector.Reveal()->expiresAt == 1800);
    now = 1500;
    selector.Publish(1, 100, pointId, 9001, policy);
    CHECK(selector.Reveal()->expiresAt == 1800);
    CHECK_FALSE(selector.IsRevealed(2, 100, pointId));
    selector.Deplete(1, 100, pointId, policy);
    CHECK_FALSE(selector.Reveal());
    const auto depleted = selector.Select(1, 100, "mining", 1, false, policy, candidates);
    CHECK(depleted.size() == 47);
    CHECK_FALSE(std::binary_search(depleted.begin(), depleted.end(), pointId));
    CHECK(selector.Select(2, 100, "mining", 1, false, policy, candidates) == other);
    // A two-point filter proves bucket eligibility separately from lease expiry.
    const std::array<const GatheringPoint*, 2> pair{ &points[0], &points[1] };
    TruthNodeSelector                          bucket(9173, [&]
                                                      {
                                 return now;
                                                      });
    REQUIRE(bucket.Select(1, 100, "mining", 1, false, policy, pair).size() == 2);
    bucket.Deplete(1, 100, 1, policy);
    CHECK(bucket.Select(1, 100, "mining", 1, false, policy, pair) == std::vector<std::uint32_t>{ 2U });
    now = 1799;
    bucket.Publish(1, 100, 2, 9002, policy);
    now = 1800;
    CHECK((bucket.Select(1, 100, "mining", 1, false, policy, pair) == std::vector<std::uint32_t>{ 1U, 2U }));
    CHECK(bucket.IsRevealed(1, 100, 2));
    CHECK(bucket.Reveal()->expiresAt == 2399);
    bucket.Publish(1, 100, 2, 9002, policy);
    CHECK(bucket.Reveal()->expiresAt == 2399);
    now = 2399;
    CHECK_FALSE(bucket.IsRevealed(1, 100, 2));
    bucket.ClearReveal();
    CHECK(bucket.Select(1, 100, "mining", 1, false, policy, pair).size() == 2);
}

TEST_CASE("Appended gathering points keep earlier actor ids", "[map][gathering][gathering-actor-spawn]")
{
    const auto catalogs = bahamut::map::LoadActivityCatalogs();
    INFO(catalogs.message);
    REQUIRE(catalogs.Succeeded());
    const auto& full = *catalogs.gathering;

    std::vector<bahamut::map::gathering::GatheringPoint> earlier;
    std::vector<bahamut::map::ZoneDefinition>            zones;
    for (const auto& point : full.Points())
    {
        if (point.id <= 2961)
        {
            earlier.push_back(point);
        }
        if (std::none_of(zones.begin(), zones.end(), [&](const auto& zone)
                         {
                             return zone.id == point.zoneId;
                         }))
        {
            bahamut::map::ZoneDefinition zone;
            zone.id        = point.zoneId;
            zone.zoneName  = "zone" + std::to_string(point.zoneId);
            zone.placeName = zone.zoneName;
            zone.classPath = "/Area/Zone/ZoneMaster";
            zones.push_back(std::move(zone));
        }
    }
    const bahamut::map::GatheringCatalog before(std::move(earlier), full.Pools(), full.Entries());
    const bahamut::map::ZoneRegistry     registry = *bahamut::map::BuildZoneRegistry(zones).registry;

    std::vector<bahamut::map::MapBattleNpcAppearanceEntry> appearances;
    for (const std::uint32_t classId : kGatheringActorClassIds)
    {
        bahamut::map::MapBattleNpcAppearanceEntry appearance;
        appearance.actorClassId = classId;
        appearances.push_back(appearance);
    }
    const auto build = [&](const bahamut::map::GatheringCatalog& catalog)
    {
        return bahamut::map::BuildGatheringActorSpawn(
            catalog, *catalogs.fishing, registry, bahamut::map::ScriptActorLookup{}, MakeActorClassCatalog(), appearances);
    };
    const auto oldSpawn = build(before);
    const auto newSpawn = build(full);
    REQUIRE(oldSpawn.Succeeded());
    REQUIRE(newSpawn.Succeeded());
    REQUIRE(newSpawn.bindings.size() == oldSpawn.bindings.size() + 380);

    std::map<std::uint32_t, std::uint32_t> actorByPoint;
    std::set<std::uint32_t>                actorIds;
    std::map<std::uint32_t, std::size_t>   perZone;
    for (const auto& binding : newSpawn.bindings)
    {
        CHECK(actorIds.insert(binding.actorId).second);
        actorByPoint.emplace(binding.pointId, binding.actorId);
        ++perZone[binding.zoneId];
    }
    for (const auto& binding : oldSpawn.bindings)
    {
        CHECK(actorByPoint[binding.pointId] == binding.actorId);
    }
    CHECK(perZone[150] == 429);
    CHECK(perZone[152] == 714);
}

TEST_CASE("Treespeak harvesting selection stays within its group limit and spacing", "[map][gathering][gathering-actor-spawn]")
{
    using namespace bahamut::map::gathering;
    const auto catalogs = bahamut::map::LoadActivityCatalogs();
    INFO(catalogs.message);
    REQUIRE(catalogs.Succeeded());
    const NodeSelectionPolicy          policy = *catalogs.gathering->Policy();
    std::vector<const GatheringPoint*> candidates;
    std::size_t                        ordinary = 0;
    for (const auto& point : catalogs.gathering->Points())
    {
        if (point.placeId == 2028 && point.gatheringType == "harvesting")
        {
            candidates.push_back(&point);
            ordinary += !point.requiresTruth;
        }
    }
    REQUIRE(ordinary == 69);

    NormalNodeSelector selector(9173, []
                                {
                                    return 1200U;
                                });
    const auto         selected = selector.Select(1, 152, policy, candidates);
    REQUIRE_FALSE(selected.empty());
    CHECK(selected.size() <= policy.normalGroupLimit);
    const auto isSelected = [&](const GatheringPoint* point)
    {
        return std::binary_search(selected.begin(), selected.end(), point->id);
    };
    for (const auto* point : candidates)
    {
        if (point->requiresTruth)
        {
            CHECK_FALSE(isSelected(point));
            continue;
        }
        std::size_t neighbours = 0;
        for (const auto* other : candidates)
        {
            neighbours += other != point && isSelected(other) &&
                          point->DistanceSquared(other->posX, other->posZ) < policy.normalSpacing * policy.normalSpacing;
        }
        CAPTURE(point->id);
        if (isSelected(point))
        {
            CHECK(neighbours == 0);
        }
        else
        {
            CHECK((neighbours > 0 || selected.size() == policy.normalGroupLimit));
        }
    }
}
