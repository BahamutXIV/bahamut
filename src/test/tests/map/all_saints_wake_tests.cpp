#include "actor/script/script_actors.h"
#include "actor/static_actors.h"
#include "common/db/fake_database.h"
#include "db/database.h"
#include "environment/eorzea_time.h"
#include "environment/zone_weather.h"
#include "harness/starter_actions.h"
#include "harness/temp_directory.h"
#include "harness/test_application.h"
#include "harness/test_player.h"
#include "hash/murmur2.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "lua/lua_handle_resolver.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "lua/lua_reloader.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime.h"
#include "map_runtime_movement.h"
#include "map_settings.h"
#include "protocol/opcodes.h"
#include "quest_progression.h"
#include "settings.h"
#include "tests/map/item_change_saves.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

std::optional<bahamut::protocol::SubPacket> BuildPositionUpdatePacket(
    std::uint32_t sessionId, float x, float y, float z, float rotation, std::uint16_t moveState);
std::optional<bahamut::protocol::SubPacket> BuildLanguageCodePacket(
    std::uint32_t sessionId, std::uint32_t languageCode);

namespace
{

using namespace bahamut::map;

// Far from every seamless box, so login placement keeps the player in the requested zone.
constexpr CharacterPosition kOffSeamPosition{ 5000.0, 0.0, 5000.0, 0.0 };

struct SettingsScope
{
    MapSettings                    active  = ActiveMapSettings();
    bahamut::settings::SettingsMap process = bahamut::settings::settingsMap;

    SettingsScope()
    {
        SetActiveMapSettings(MapSettings{});
        bahamut::settings::Set("main.ALL_SAINTS_WAKE", std::string("off"));
    }

    ~SettingsScope()
    {
        SetActiveMapSettings(active);
        bahamut::settings::settingsMap = std::move(process);
        bahamut::settings::detail::generation.fetch_add(1, std::memory_order_release);
    }
};

ZoneRegistry CityZones()
{
    ZoneRegistry zones;
    for (const auto id : { 133U, 230U, 155U, 206U, 175U, 209U })
    {
        ZoneDefinition zone;
        zone.id         = id;
        zone.dayMusic   = 10;
        zone.nightMusic = 11;
        REQUIRE(zones.AddZone(std::move(zone)) == ZoneRegistryError::None);
    }
    return zones;
}

void Mode(const AllSaintsWakeMode mode)
{
    auto settings          = ActiveMapSettings();
    settings.allSaintsWake = mode;
    SetActiveMapSettings(settings);
    bahamut::settings::Set("main.ALL_SAINTS_WAKE", std::string(AllSaintsWakeModeName(mode)));
}

std::vector<std::uint32_t> AllSaintsWakeClassIds(const AllSaintsWakeDefinition& policy)
{
    std::vector<std::uint32_t> classes{ policy.basketClassId };
    for (const auto& city : policy.cities)
    {
        classes.push_back(city.runnerClassId);
        classes.insert(classes.end(), city.disguiseClasses.begin(), city.disguiseClasses.end());
    }
    std::sort(classes.begin(), classes.end());
    classes.erase(std::unique(classes.begin(), classes.end()), classes.end());
    return classes;
}

template <typename Packet>
std::vector<std::uint16_t> PresentationIds(
    const std::vector<Packet>&               packets,
    const bahamut::protocol::MapServerOpcode opcode)
{
    std::vector<std::uint16_t> ids;
    for (const auto& packet : packets)
    {
        const auto packetOpcode = [&]()
        {
            if constexpr (requires { packet.opcode; })
            {
                return packet.opcode;
            }
            else
            {
                return packet.GameOpcode().value_or(0);
            }
        }();
        if (packetOpcode == static_cast<std::uint16_t>(opcode))
        {
            REQUIRE(packet.payload.size() >= 3);
            ids.push_back(static_cast<std::uint16_t>(packet.payload[0] | (packet.payload[1] << 8)));
        }
    }
    return ids;
}

// These cases cover the unscheduled-city weather path, so Limsa leaves the normal schedule.
void UnscheduleNormalWeather(bahamut::map::MapRuntime& runtime)
{
    const bahamut::tests::harness::ProcessTempDirectory empty("bahamut_asw_weather", "unscheduled");
    runtime.SetRegionWeatherPools(runtime.RegionWeatherPools(), empty.Path());
}

} // namespace

TEST_CASE("ASW quest routes all three runners", "[map][seasonal][asw][all-saints-wake]")
{
    using namespace bahamut::test::map_lua_runtime;
    SettingsScope                  settings;
    bahamut::test::TestApplication app;
    app.SetAllSaintsWakeClock({ RealMillisCeil(EorzeaClock::Hours{ 19 }), 10, 18 });
    Mode(AllSaintsWakeMode::On);
    app.Runtime().ReconcileAllSaintsWake();
    const auto& cities = app.Runtime().AllSaintsWakePolicy().cities;
    REQUIRE(cities.size() == 3);
    const std::array<std::string, 3> starts{ "processEventHWLStart", "processEventHWGStart", "processEventHWUStart" };
    constexpr std::uint32_t          questId = 110800;

    const auto contains = [](const auto& result, const std::string_view text)
    {
        return std::any_of(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                           {
                               return packet.opcode == 0x0130 && std::search(packet.payload.begin(), packet.payload.end(), text.begin(), text.end()) != packet.payload.end();
                           });
    };

    bahamut::lua::LuaHost markerHost(std::filesystem::current_path() / "scripts");
    REQUIRE(markerHost.StartupSucceeded());
    LuaHostMapRuntime markers(markerHost, ProjectStaticActors());
    markers.SetAllSaintsWakeHandler({}, [&]()
                                    {
                                        return app.Runtime().AllSaintsWake();
                                    });
    const auto journal = [&](MapSession& session)
    {
        auto status = markers.CallQuestHookById(session, session.zoneId, "", questId, "getJournalMarkers", false);
        INFO(status.message);
        REQUIRE(status.Succeeded());
        std::vector<std::uint32_t> values;
        for (const auto& value : status.returnValues)
        {
            values.push_back(static_cast<std::uint32_t>(value.numberValue));
        }
        return values;
    };
    const std::array<std::vector<std::uint32_t>, 3> cityMarkers{
        std::vector<std::uint32_t>{ 11500701, 11500704, 11500705, 11500706 },
        std::vector<std::uint32_t>{ 11500702, 11500707, 11500708 },
        std::vector<std::uint32_t>{ 11500703, 11500709, 11500710, 11500711 }
    };

    for (std::size_t index = 0; index < cities.size(); ++index)
    {
        INFO(index);
        const auto&               city   = cities[index];
        const auto                runner = MakeNpcActorId(city.runnerZoneId,
                                                          kAllSaintsWakeActorNumberBase + static_cast<std::uint32_t>(index) * kAllSaintsWakeCityActorNumberCount);
        bahamut::test::PlayerSpec seed;
        seed.sessionId = 0xC100U + static_cast<std::uint32_t>(index);
        seed.zoneId    = city.runnerZoneId;
        seed.position  = city.runnerHome;
        seed.name      = "QuestRunner" + std::to_string(index);
        seed.gmLevel   = 3;
        app.RegisterPlayer(seed);
        bahamut::test::TestPlayer player(app, seed.sessionId);
        REQUIRE(player.Login().succeeded);
        REQUIRE(player.CompleteZoneIn().succeeded);
        auto offer = player.StartEvent(runner, "talkDefault", 1);
        REQUIRE(offer.succeeded);
        CHECK(contains(offer, starts[index]));
        CHECK_FALSE(player.HasQuest(questId));
        auto refusal = player.UpdateEvent(runner, std::nullopt, LuaNumberTail({ 0 }));
        REQUIRE(refusal.succeeded);
        CHECK_FALSE(player.HasQuest(questId));
        for (const auto declined : { -3, 2 })
        {
            REQUIRE(player.StartEvent(runner, "talkDefault", 1).succeeded);
            REQUIRE(player.UpdateEvent(runner, std::nullopt, LuaNumberTail({ declined })).succeeded);
            CHECK_FALSE(player.HasQuest(questId));
        }
        REQUIRE(player.StartEvent(runner, "talkDefault", 1).succeeded);
        const auto accepted = player.UpdateEvent(runner, std::nullopt, LuaNumberTail({ 1 }));
        INFO(accepted.errorName);
        REQUIRE(accepted.succeeded);
        REQUIRE(player.HasQuest(questId));
        CHECK(player.QuestPhase(questId) == 0);
        CHECK(player.GetCharVar("Quest[110800]Milestone:hunt:start") == 1);
        auto* session = app.Runtime().Sessions().GetSession(seed.sessionId);
        REQUIRE(session != nullptr);
        CHECK(journal(*session) == cityMarkers[index]);
        const auto holding = player.StartEvent(runner, "talkDefault", 1);
        REQUIRE(holding.succeeded);
        CHECK_FALSE(contains(holding, starts[index]));

        const auto other = (index + 1) % cities.size();
        REQUIRE(player.GotoZone(cities[other].runnerZoneId));
        REQUIRE(player.CompleteZoneIn().succeeded);
        session = app.Runtime().Sessions().GetSession(seed.sessionId);
        CHECK(journal(*session) == cityMarkers[other]);
        REQUIRE(player.SendChat("!quest remove 110800").succeeded);
        CHECK_FALSE(player.HasQuest(questId));
        CHECK(player.GetCharVar("Quest[110800]Milestone:hunt:start") == 0);

        seed.sessionId += 0x100;
        seed.name            = "CompletedRunner" + std::to_string(index);
        seed.completedQuests = { questId };
        app.RegisterPlayer(seed);
        bahamut::test::TestPlayer completed(app, seed.sessionId);
        REQUIRE(completed.Login().succeeded);
        REQUIRE(completed.CompleteZoneIn().succeeded);
        auto after = completed.StartEvent(runner, "talkDefault", 1);
        REQUIRE(after.succeeded);
        CHECK_FALSE(contains(after, starts[index]));
        CHECK_FALSE(completed.HasQuest(questId));
    }
}

TEST_CASE("ASW runner offer resumes with stale dusk authority", "[map][seasonal][asw][all-saints-wake]")
{
    using namespace bahamut::test::map_lua_runtime;
    SettingsScope                  settings;
    bahamut::test::TestApplication app;
    app.SetAllSaintsWakeClock({ RealMillisCeil(EorzeaClock::Hours{ 18 }), 10, 18 });
    Mode(AllSaintsWakeMode::Auto);
    app.Runtime().ReconcileAllSaintsWake();
    const auto&               city    = app.Runtime().AllSaintsWakePolicy().cities.front();
    const auto                runner  = MakeNpcActorId(city.runnerZoneId, kAllSaintsWakeActorNumberBase);
    const auto                questId = app.Runtime().AllSaintsWakePolicy().questId;
    bahamut::test::PlayerSpec seed;
    seed.sessionId = 0xC401;
    seed.zoneId    = city.runnerZoneId;
    seed.position  = city.runnerHome;
    seed.name      = "StaleDuskOffer";
    app.RegisterPlayer(seed);
    bahamut::test::TestPlayer player(app, seed.sessionId);
    REQUIRE(player.Login().succeeded);
    REQUIRE(player.CompleteZoneIn().succeeded);
    REQUIRE(player.StartEvent(runner, "talkDefault", 1).succeeded);
    auto* session = app.Runtime().Sessions().GetSession(seed.sessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->eventCoroutineWait.has_value());
    const auto coroutineId = session->eventCoroutineWait->coroutineId;
    const auto generation  = app.Runtime().AllSaintsWake().generation;

    app.SetAllSaintsWakeClock({ RealMillisCeil(EorzeaClock::Hours{ 19 }), 10, 18 });
    app.TickWorld(RealMillisCeil(EorzeaClock::Hours{ 19 }));
    REQUIRE(app.Runtime().AllSaintsWake().generation == generation + 1);
    REQUIRE(session->eventCoroutineWait.has_value());
    REQUIRE(session->eventCoroutineWait->coroutineId == coroutineId);
    REQUIRE(session->currentEventOwner == runner);
    const auto stale = player.UpdateEvent(runner, std::nullopt, LuaNumberTail({ 1 }));
    INFO(stale.errorName);
    REQUIRE(stale.succeeded);
    CHECK(std::any_of(stale.clientSends.begin(), stale.clientSends.end(), [](const auto& packet)
                      {
                          return packet.opcode == 0x0131;
                      }));
    CHECK_FALSE(session->eventCoroutineWait.has_value());
    CHECK_FALSE(player.HasQuest(questId));
    CHECK(player.GetCharVar("Quest[110800]Milestone:hunt:start") == 0);

    REQUIRE(player.StartEvent(runner, "talkDefault", 1).succeeded);
    REQUIRE(player.UpdateEvent(runner, std::nullopt, LuaNumberTail({ 1 })).succeeded);
    CHECK(player.HasQuest(questId));
}

TEST_CASE("ASW test applications default to inactive", "[map][seasonal][asw][all-saints-wake]")
{
    bahamut::test::TestApplication app;
    const auto                     baseline = app.ActorSpawnCount();
    app.SetAllSaintsWakeClock({ RealMillisCeil(EorzeaClock::Hours{ 19 }), 10, 18 });
    app.TickWorld(RealMillisCeil(EorzeaClock::Hours{ 19 }));
    CHECK_FALSE(app.Runtime().AllSaintsWake().active);
    CHECK(app.ActorSpawnCount() == baseline);
}

TEST_CASE("ASW populations reconcile each city", "[map][seasonal][asw][all-saints-wake]")
{
    SettingsScope settings;
    Mode(AllSaintsWakeMode::Off);
    bahamut::test::TestApplication app;
    auto&                          runtime  = app.Runtime();
    const auto                     baseline = app.ActorSpawnCount();
    const auto                     normal   = bahamut::test::ProductionActorSpawnDefinitions(230);
    runtime.SetAllSaintsWakeRandom([](const std::uint32_t upper)
                                   {
                                       return upper - 1;
                                   });
    app.SetAllSaintsWakeClock({ RealMillisCeil(EorzeaClock::Hours{ 18 }), 10, 18 });
    Mode(AllSaintsWakeMode::Auto);
    runtime.ReconcileAllSaintsWake();
    const auto& policy = runtime.AllSaintsWakePolicy();
    REQUIRE(policy.cities.size() == 3);
    REQUIRE(runtime.AllSaintsWake().active);
    CHECK_FALSE(runtime.AllSaintsWake().night);
    QueryScriptActors query;
    const auto        metadata = query.GetActorClassDefinitions(AllSaintsWakeClassIds(policy));
    INFO(metadata.dbStatus.message);
    REQUIRE(metadata.Succeeded());
    REQUIRE(metadata.definitions.size() == 13);
    REQUIRE(app.ActorSpawnCount() == baseline + 3);
    // Populace flags 19 set properties 0, 1 and 4; with flags 0 the client drew no nameplates.
    for (const auto& definition : metadata.definitions)
    {
        INFO("actorClassId=" << definition.actorClassId);
        CHECK(definition.propertyFlags == 19);
        const auto plan = BuildScriptActorInitPlan(definition);
        REQUIRE(plan.Succeeded());
        REQUIRE(plan.entries.front().kind == ScriptActorSpawnEntryKind::SetActorPropertyInitPacket);
        const auto& init = *plan.entries.front().packet;
        for (const std::string_view name : { "charaWork.property[0]", "charaWork.property[1]", "charaWork.property[4]" })
        {
            // Byte entries are encoded as size 1, the little-endian MurmurHash2 id, then the value.
            const auto       id = bahamut::hash::MurmurHash2(name);
            const std::array entry{ std::uint8_t{ 1 }, static_cast<std::uint8_t>(id), static_cast<std::uint8_t>(id >> 8), static_cast<std::uint8_t>(id >> 16), static_cast<std::uint8_t>(id >> 24), std::uint8_t{ 1 } };
            INFO(name);
            CHECK(std::search(init.payload.begin(), init.payload.end(), entry.begin(), entry.end()) != init.payload.end());
        }
    }

    const auto seasonalIds = [](const auto& packets, const std::uint16_t opcode)
    {
        std::set<std::uint32_t> ids;
        for (const auto& packet : packets)
        {
            const auto number = packet.sourceId & 0x7FFFFU;
            if (packet.opcode == opcode && number >= kAllSaintsWakeActorNumberBase &&
                number < kAllSaintsWakeActorNumberBase + kAllSaintsWakeCityActorNumberCount * kAllSaintsWakeCityCountLimit &&
                ZoneIdFromNpcActorId(packet.sourceId).has_value())
            {
                ids.insert(packet.sourceId);
            }
        }
        return ids;
    };
    const auto clientSends = [](const auto& packets)
    {
        std::vector<bahamut::test::ClientSendView> views;
        for (const auto& packet : packets)
        {
            views.push_back({ packet.GameOpcode().value_or(0), packet.header.sourceId, packet.header.targetId, packet.payload });
        }
        return views;
    };
    std::vector<std::unique_ptr<bahamut::test::TestPlayer>> runners;
    std::vector<std::uint32_t>                              runnerIds;
    for (std::size_t cityIndex = 0; cityIndex < policy.cities.size(); ++cityIndex)
    {
        const auto& city = policy.cities[cityIndex];
        REQUIRE(city.homes.size() == 22);
        CHECK(city.impSlots == 3);
        bahamut::test::PlayerSpec seed;
        seed.sessionId = 0xA100U + static_cast<std::uint32_t>(cityIndex);
        seed.name      = "PopulationRunner" + std::to_string(cityIndex);
        seed.gmLevel   = 3;
        seed.zoneId    = city.runnerZoneId;
        seed.position  = city.runnerHome;
        app.RegisterPlayer(seed);
        auto       player = std::make_unique<bahamut::test::TestPlayer>(app, seed.sessionId);
        const auto login  = player->Login();
        REQUIRE(login.succeeded);
        const auto ids = seasonalIds(login.zoneInClientSends, 0x00CA);
        REQUIRE(ids.size() == 1);
        CHECK((*ids.begin() & 0x7FFFFU) == kAllSaintsWakeActorNumberBase + cityIndex * kAllSaintsWakeCityActorNumberCount);
        runnerIds.push_back(*ids.begin());
        REQUIRE(player->CompleteZoneIn().succeeded);
        static_cast<void>(player->DrainPendingSessionSends());
        runners.push_back(std::move(player));
    }
    CHECK(policy.cities[2].runnerZoneId == 175);
    CHECK(policy.cities[2].impZoneId == 209);
    for (const auto& definition : metadata.definitions)
    {
        const bool disguise = definition.actorClassId >= 1001792 && definition.actorClassId <= 1001800;
        CHECK(definition.classPath == (disguise ? "/chara/npc/populace/PopulaceHalloweenTrans" : "/chara/npc/populace/PopulaceStandard"));
        CHECK_FALSE(definition.encodedInitParams.empty());
        REQUIRE(definition.eventConditions.has_value());
        REQUIRE(definition.eventConditions->talkEventConditions.size() == 1);
        CHECK(definition.eventConditions->talkEventConditions[0].conditionName == "talkDefault");
    }

    runners[0]->SeedCurrentTarget(runnerIds[0]);
    const auto despawn = runners[0]->SendChat("!despawnactor");
    REQUIRE(despawn.succeeded);
    CHECK(app.ActorSpawnCount() == baseline + 2);
    auto       gmRemoved = seasonalIds(despawn.clientSends, 0x00CB);
    const auto gmPending = seasonalIds(runners[0]->DrainPendingSessionSends().clientSends, 0x00CB);
    gmRemoved.insert(gmPending.begin(), gmPending.end());
    CHECK(gmRemoved.contains(runnerIds[0]));
    app.TickWorld(RealMillisCeil(EorzeaClock::Hours{ 18 }));
    CHECK(app.ActorSpawnCount() == baseline + 3);
    const auto respawned = seasonalIds(runners[0]->DrainPendingSessionSends().clientSends, 0x00CA);
    CHECK(respawned == std::set<std::uint32_t>{ runnerIds[0] });
    REQUIRE(runners[0]->StartEvent(runnerIds[0], "talkDefault", 1).succeeded);

    app.SetAllSaintsWakeClock({ RealMillisCeil(EorzeaClock::Hours{ 19 }), 10, 18 });
    app.TickWorld(RealMillisCeil(EorzeaClock::Hours{ 19 }));
    REQUIRE(app.ActorSpawnCount() == baseline + 12);
    std::vector<std::set<std::uint32_t>>                    cityImps;
    std::vector<std::unique_ptr<bahamut::test::TestPlayer>> observers;
    for (std::size_t cityIndex = 0; cityIndex < policy.cities.size(); ++cityIndex)
    {
        const auto&               city = policy.cities[cityIndex];
        bahamut::test::PlayerSpec seed;
        seed.sessionId = 0xA200U + static_cast<std::uint32_t>(cityIndex);
        seed.name      = "PopulationImp" + std::to_string(cityIndex);
        seed.zoneId    = city.impZoneId;
        seed.position  = city.homes[0].imp;
        app.RegisterPlayer(seed);
        auto       player = std::make_unique<bahamut::test::TestPlayer>(app, seed.sessionId);
        const auto login  = player->Login();
        REQUIRE(login.succeeded);
        REQUIRE(player->CompleteZoneIn().succeeded);
        static_cast<void>(player->DrainPendingSessionSends());
        std::set<std::uint32_t>                    ids;
        std::set<std::uint32_t>                    observedClasses;
        std::map<std::uint32_t, CharacterPosition> positions;
        const auto                                 collect = [&](const auto& packets)
        {
            for (const auto& packet : packets)
            {
                if (packet.opcode == 0x00CC && packet.payload.size() >= 0x44 &&
                    std::string(packet.payload.begin() + 0x24, packet.payload.begin() + 0x44).starts_with("PopulaceHalloweenTrans"))
                {
                    ids.insert(packet.sourceId);
                    const auto definition = std::find_if(metadata.definitions.begin(), metadata.definitions.end(), [&](const auto& candidate)
                                                         {
                                                             return candidate.encodedInitParams.size() <= packet.payload.size() - 0x44 &&
                                                                    std::equal(candidate.encodedInitParams.begin(), candidate.encodedInitParams.end(), packet.payload.begin() + 0x44);
                                                         });
                    REQUIRE(definition != metadata.definitions.end());
                    CHECK(std::find(city.disguiseClasses.begin(), city.disguiseClasses.end(), definition->actorClassId) != city.disguiseClasses.end());
                    observedClasses.insert(definition->actorClassId);
                }
            }
            for (const auto& packet : packets)
            {
                if (packet.opcode != 0x00CE || !ids.contains(packet.sourceId))
                {
                    continue;
                }
                REQUIRE(packet.payload.size() >= 24);
                const auto number = [&](const std::size_t offset)
                {
                    std::uint32_t value = 0;
                    for (std::size_t byte = 0; byte < 4; ++byte)
                    {
                        value |= static_cast<std::uint32_t>(packet.payload[offset + byte]) << (byte * 8);
                    }
                    return static_cast<double>(std::bit_cast<float>(value));
                };
                positions[packet.sourceId] = { number(8), number(12), number(16), number(20) };
            }
        };
        collect(login.zoneInClientSends);
        auto* session = runtime.Sessions().GetSession(seed.sessionId);
        REQUIRE(session != nullptr);
        const auto move = [&](const CharacterPosition& position)
        {
            const auto packet = BuildPositionUpdatePacket(seed.sessionId, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
            REQUIRE(packet.has_value());
            const auto result = bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *packet);
            CHECK(result.error == MapRuntimeError::None);
            collect(clientSends(result.clientSends));
        };
        for (const auto& home : city.homes)
        {
            move(home.imp);
            const auto streamed = player->DrainPendingSessionSends();
            CHECK(streamed.succeeded);
            collect(streamed.clientSends);
        }
        REQUIRE(ids.size() == 3);
        CHECK(observedClasses.size() == 3);
        REQUIRE(positions.size() == 3);
        bool firstHomeSelected = false;
        for (const auto& [id, position] : positions)
        {
            const auto matches = [&](const AllSaintsWakeHome& home)
            {
                return position.x == static_cast<float>(home.imp.x) && position.y == static_cast<float>(home.imp.y) &&
                       position.z == static_cast<float>(home.imp.z) && position.rotation == static_cast<float>(home.imp.rotation);
            };
            CHECK(std::any_of(city.homes.begin(), city.homes.end(), matches));
            firstHomeSelected = firstHomeSelected || matches(city.homes[0]);
            for (const auto& [otherId, other] : positions)
            {
                if (id != otherId)
                {
                    const auto dx = position.x - other.x;
                    const auto dz = position.z - other.z;
                    CHECK(dx * dx + dz * dz >= policy.minimumImpDistance * policy.minimumImpDistance);
                }
            }
        }
        CHECK(firstHomeSelected);
        move(city.homes[0].imp);
        static_cast<void>(player->DrainPendingSessionSends());
        std::set<std::uint32_t> nearby;
        for (const auto id : session->streamedActorIds)
        {
            if (ids.contains(id))
            {
                nearby.insert(id);
            }
        }
        REQUIRE_FALSE(nearby.empty());
        const auto away = BuildPositionUpdatePacket(seed.sessionId, 10000.0F, 0.0F, 10000.0F, 0.0F, 2);
        REQUIRE(away.has_value());
        const auto movedAway = bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *away);
        REQUIRE(movedAway.error == MapRuntimeError::None);
        const auto removed = seasonalIds(clientSends(movedAway.clientSends), 0x00CB);
        CHECK(std::includes(removed.begin(), removed.end(), nearby.begin(), nearby.end()));
        for (const auto id : ids)
        {
            CHECK(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), id) == session->streamedActorIds.end());
        }
        const auto home = BuildPositionUpdatePacket(seed.sessionId, static_cast<float>(city.homes[0].imp.x), static_cast<float>(city.homes[0].imp.y), static_cast<float>(city.homes[0].imp.z), 0.0F, 2);
        REQUIRE(home.has_value());
        const auto movedHome = bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *home);
        REQUIRE(movedHome.error == MapRuntimeError::None);
        const auto reentered = seasonalIds(clientSends(movedHome.clientSends), 0x00CA);
        CHECK(std::any_of(reentered.begin(), reentered.end(), [&](const auto id)
                          {
                              return ids.contains(id);
                          }));
        app.TickWorld(RealMillisCeil(EorzeaClock::Hours{ 19 }) + 1);
        CHECK(seasonalIds(player->DrainPendingSessionSends().clientSends, 0x00CA).empty());
        REQUIRE(player->GotoZone(131));
        REQUIRE(player->CompleteZoneIn().succeeded);
        session = runtime.Sessions().GetSession(seed.sessionId);
        for (const auto id : ids)
        {
            CHECK(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), id) == session->streamedActorIds.end());
        }
        MapRuntimeResult returned;
        REQUIRE(runtime.Movement().ChangePlayerZone(returned, seed.sessionId, city.impZoneId, city.homes[0].imp, 0, std::nullopt, 0));
        const auto returnedIds = seasonalIds(clientSends(returned.zoneInClientSends), 0x00CA);
        CHECK(std::any_of(returnedIds.begin(), returnedIds.end(), [&](const auto id)
                          {
                              return ids.contains(id);
                          }));
        REQUIRE(player->CompleteZoneIn().succeeded);
        static_cast<void>(player->DrainPendingSessionSends());
        cityImps.push_back(ids);
        observers.push_back(std::move(player));
        std::uint32_t dawnIndex = 0;
        for (const auto& [actorId, position] : positions)
        {
            bahamut::test::PlayerSpec dawnSeed;
            dawnSeed.sessionId = 0xA300U + static_cast<std::uint32_t>(cityIndex) * 16U + dawnIndex++;
            dawnSeed.name      = "PopulationDawn" + std::to_string(actorId);
            dawnSeed.zoneId    = city.impZoneId;
            dawnSeed.position  = position;
            app.RegisterPlayer(dawnSeed);
            auto       observer = std::make_unique<bahamut::test::TestPlayer>(app, dawnSeed.sessionId);
            const auto arrival  = observer->Login();
            REQUIRE(arrival.succeeded);
            REQUIRE(seasonalIds(arrival.zoneInClientSends, 0x00CA).contains(actorId));
            REQUIRE(observer->CompleteZoneIn().succeeded);
            static_cast<void>(observer->DrainPendingSessionSends());
            cityImps.push_back(ids);
            observers.push_back(std::move(observer));
        }
    }

    std::vector<std::set<std::uint32_t>> streamedAtDawn;
    std::set<std::uint32_t>              dawnCoverage;
    for (std::size_t index = 0; index < observers.size(); ++index)
    {
        const auto*             session = runtime.Sessions().GetSession(observers[index]->SessionId());
        std::set<std::uint32_t> streamed;
        for (const auto id : session->streamedActorIds)
        {
            if (cityImps[index].contains(id))
            {
                streamed.insert(id);
            }
        }
        REQUIRE_FALSE(streamed.empty());
        dawnCoverage.insert(streamed.begin(), streamed.end());
        streamedAtDawn.push_back(std::move(streamed));
    }
    REQUIRE(dawnCoverage.size() == 9);
    app.SetAllSaintsWakeClock({ RealMillisCeil(EorzeaClock::Hours{ 24 + 5 }), 10, 18 });
    app.TickWorld(RealMillisCeil(EorzeaClock::Hours{ 24 + 5 }));
    CHECK(app.ActorSpawnCount() == baseline + 3);
    for (std::size_t index = 0; index < observers.size(); ++index)
    {
        const auto removed = seasonalIds(observers[index]->DrainPendingSessionSends().clientSends, 0x00CB);
        CHECK(removed == streamedAtDawn[index]);
        const auto* session = runtime.Sessions().GetSession(observers[index]->SessionId());
        for (const auto id : cityImps[index])
        {
            CHECK(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), id) == session->streamedActorIds.end());
        }
    }
    Mode(AllSaintsWakeMode::Off);
    runtime.ReconcileAllSaintsWake();
    CHECK(app.ActorSpawnCount() == baseline);
    for (std::size_t index = 0; index < runners.size(); ++index)
    {
        const auto removed = seasonalIds(runners[index]->DrainPendingSessionSends().clientSends, 0x00CB);
        CHECK(removed.contains(runnerIds[index]));
    }
    const auto after = bahamut::test::ProductionActorSpawnDefinitions(230);
    REQUIRE(after.size() == normal.size());
    for (std::size_t index = 0; index < after.size(); ++index)
    {
        CHECK(after[index].actorId == normal[index].actorId);
    }
    runtime.TickWorld(RealMillisCeil(EorzeaClock::Hours{ 24 + 5 }) + 1);
    for (auto& player : runners)
    {
        CHECK(seasonalIds(player->DrainPendingSessionSends().clientSends, 0x00CA).empty());
    }
}

TEST_CASE("ASW catalog loads lazily and bounds retries", "[map][seasonal][asw][all-saints-wake]")
{
    SettingsScope settings;
    Mode(AllSaintsWakeMode::Auto);
    bahamut::lua::LuaHost    host(std::filesystem::current_path() / "scripts");
    LuaHostMapRuntime        luaRuntime(host);
    auto                     zones = CityZones();
    AllSaintsWakeClockSample clock{ RealMillisCeil(EorzeaClock::Hours{ 19 }), 10, 18 };

    SECTION("construction is query-free and failures retry after five real minutes")
    {
        bahamut::db::testing::ScopedFakeDatabase fake;
        SeededMapRuntime                         runtime(zones, luaRuntime, [&]()
                                                         {
                                     return clock;
                                                         });
        CHECK(runtime.AllSaintsWake().active);
        REQUIRE(fake.db.calls.empty());
        runtime.ReconcileAllSaintsWake();
        REQUIRE(fake.db.calls.size() == 1);
        CHECK(fake.db.calls[0].query.find("WHERE actor_class.id IN (") != std::string::npos);
        CHECK(fake.db.calls[0].params.size() == 13);
        constexpr std::uint64_t retryIntervalMillis = 5 * 60 * 1000U;
        // TickWorld reconciles using the injected seasonal clock, not its tick argument.
        runtime.TickWorld(clock.unixMillis);
        clock.unixMillis += retryIntervalMillis - 1;
        runtime.TickWorld(clock.unixMillis);
        CHECK(fake.db.calls.size() == 1);
        ++clock.unixMillis;
        runtime.TickWorld(clock.unixMillis);
        REQUIRE(fake.db.calls.size() == 2);
        runtime.ReconcileAllSaintsWake();
        CHECK(fake.db.calls.size() == 2);

        clock.unixMillis -= 2 * retryIntervalMillis;
        runtime.TickWorld(clock.unixMillis);
        CHECK(fake.db.calls.size() == 2);
        clock.unixMillis += retryIntervalMillis - 1;
        runtime.TickWorld(clock.unixMillis);
        CHECK(fake.db.calls.size() == 2);
        ++clock.unixMillis;
        runtime.TickWorld(clock.unixMillis);
        REQUIRE(fake.db.calls.size() == 3);
        runtime.ReconcileAllSaintsWake();
        CHECK(fake.db.calls.size() == 3);

        clock.localMonth = 11;
        clock.localDay   = 16;
        runtime.ReconcileAllSaintsWake();
        clock.localMonth = 10;
        clock.localDay   = 18;
        runtime.ReconcileAllSaintsWake();
        CHECK(fake.db.calls.size() == 4);
    }

    SECTION("cached classes and impossible homes do not retry each tick")
    {
        const auto definition = luaRuntime.AllSaintsWakePolicy();
        REQUIRE(definition.has_value());
        bahamut::db::testing::ScopedFakeDatabase fake;
        const std::vector<std::string>           columns{
            "actor_class_id", "class_path", "property_flags", "display_name_id", "event_conditions", "base", "size", "hair_style", "hair_highlight_color", "hair_variation", "face_type", "characteristics", "characteristics_color", "face_eyebrows", "face_iris_size", "face_eye_shape", "face_nose", "face_features", "face_mouth", "ears", "hair_color", "skin_color", "eye_color", "voice", "main_hand", "off_hand", "sp_main_hand", "sp_off_hand", "throwing", "pack", "pouch", "head", "body", "legs", "hands", "feet", "waist", "neck", "left_ear", "right_ear", "left_index", "right_index", "left_finger", "right_finger"
        };
        std::vector<bahamut::db::testing::Row> rows;
        for (const auto classId : AllSaintsWakeClassIds(*definition))
        {
            bahamut::db::testing::Row row(columns.size(), std::uint64_t{ 0 });
            row[0] = static_cast<std::uint64_t>(classId);
            row[1] = std::string("/Chara/Npc/Populace/PopulaceStandard");
            row[4] = std::monostate{};
            rows.push_back(std::move(row));
        }
        fake.db.enqueueSelect(columns, rows);
        fake.db.enqueueSelect(columns, std::move(rows));
        sol::state_view state(host.RawState());
        sol::table      policy       = state["bahamut"]["events"]["all_saints_wake"];
        policy["minimumImpDistance"] = 1000000000.0;
        SeededMapRuntime runtime(zones, luaRuntime, [&]()
                                 {
                                     return clock;
                                 });
        std::size_t      draws = 0;
        runtime.SetAllSaintsWakeRandom([&](const std::uint32_t upper)
                                       {
                                           ++draws;
                                           return upper - 1;
                                       });
        runtime.ReconcileAllSaintsWake();
        REQUIRE(runtime.AllSaintsWake().active);
        REQUIRE(runtime.AllSaintsWake().night);
        REQUIRE(fake.db.calls.size() == 1);
        REQUIRE(fake.db.calls[0].params.size() == 13);
        REQUIRE(draws > 0);
        const auto initialDraws = draws;
        runtime.TickWorld(clock.unixMillis);
        clock.unixMillis = RealMillisCeil(EorzeaClock::Hours{ 5 });
        runtime.TickWorld(clock.unixMillis);
        clock.unixMillis = RealMillisCeil(EorzeaClock::Hours{ 19 });
        runtime.TickWorld(clock.unixMillis);
        CHECK(draws == initialDraws);
        clock.localMonth = 11;
        clock.localDay   = 16;
        runtime.ReconcileAllSaintsWake();
        clock.localMonth = 10;
        clock.localDay   = 18;
        runtime.ReconcileAllSaintsWake();
        CHECK(draws > initialDraws);
        CHECK(fake.db.calls.size() == 2);
    }
}

TEST_CASE("ASW lifecycle reconciles production state", "[map][seasonal][asw][all-saints-wake]")
{
    SettingsScope settings;
    Mode(AllSaintsWakeMode::Auto);

    SECTION("startup, boundaries, repeated ticks, empty cities and restart")
    {
        bahamut::lua::LuaHost    host(std::filesystem::current_path() / "scripts");
        LuaHostMapRuntime        luaRuntime(host);
        auto                     zones = CityZones();
        AllSaintsWakeClockSample clock{ RealMillisCeil(EorzeaClock::Hours{ 18 }), 10, 17 };
        std::size_t              samples = 0;
        auto                     runtime = std::make_unique<SeededMapRuntime>(zones, luaRuntime, [&]()
                                                                              {
                                                              ++samples;
                                                              return clock;
                                                                              });
        REQUIRE(runtime->AllSaintsWakePolicy().cities.size() == 3);
        CHECK_FALSE(runtime->AllSaintsWake().active);
        CHECK(runtime->AllSaintsWake().generation == 1);
        auto normal = runtime->NormalZoneWeather(133);

        clock.localDay = 18;
        runtime->TickWorld(clock.unixMillis);
        CHECK(runtime->AllSaintsWake().active);
        CHECK_FALSE(runtime->AllSaintsWake().night);
        CHECK(runtime->AllSaintsWake().generation == 2);
        for (const auto& zone : zones.Zones())
        {
            CHECK(runtime->PublicZoneWeather(zone.id) == 8027);
            CHECK(runtime->NormalZoneWeather(zone.id) == normal);
            CHECK(runtime->PublicZoneMusic(zone.id, false) == 75);
            CHECK(runtime->PublicZoneMusic(zone.id, true) == 75);
        }

        runtime->SetNormalZoneWeather(133, 8004);
        normal = 8004;
        CHECK(runtime->NormalZoneWeather(133) == normal);
        CHECK(runtime->PublicZoneWeather(133) == 8027);

        clock.unixMillis = RealMillisCeil(EorzeaClock::Hours{ 19 });
        runtime->TickWorld(clock.unixMillis);
        CHECK(runtime->AllSaintsWake().night);
        CHECK(runtime->AllSaintsWake().generation == 3);

        const auto beforeZoneTicks = samples;
        static_cast<void>(runtime->TickZoneAt(133, clock.unixMillis));
        static_cast<void>(runtime->TickZoneAt(230, clock.unixMillis));
        CHECK(samples == beforeZoneTicks);
        runtime->TickWorld(clock.unixMillis);
        CHECK(samples == beforeZoneTicks + 1);

        bahamut::settings::Set("main.ALL_SAINTS_WAKE", std::string("invalid"));
        CHECK_THROWS_WITH(RefreshProcessSettingsViews(), "main.ALL_SAINTS_WAKE must be auto, on, or off");
        CHECK_NOTHROW(runtime->TickWorld(clock.unixMillis));
        CHECK(runtime->AllSaintsWake().active);
        CHECK(runtime->AllSaintsWake().generation == 3);
        bahamut::settings::Set("main.ALL_SAINTS_WAKE", std::string("auto"));

        bahamut::lua::LuaReloader reloader(host, std::filesystem::current_path() / "scripts");
        const auto                reload = reloader.ReloadFile({ std::filesystem::current_path() / "scripts/events/all_saints_wake.lua",
                                                                 bahamut::lua::FileChangeKind::Modified });
        REQUIRE(reload.action == bahamut::lua::LuaReloadAction::Reloaded);
        CHECK(host.GetGlobalNumber("bahamut.events.all_saints_wake.state.generation") == 3.0);
        runtime->TickWorld(clock.unixMillis);
        CHECK(host.GetGlobalNumber("bahamut.events.all_saints_wake.state.generation") == 3.0);
        runtime->TickWorld(clock.unixMillis + 1);
        runtime->ReconcileAllSaintsWake();
        CHECK(runtime->AllSaintsWake().generation == 3);

        clock.unixMillis = RealMillisCeil(EorzeaClock::Hours{ 24 + 5 });
        runtime->TickWorld(clock.unixMillis);
        CHECK_FALSE(runtime->AllSaintsWake().night);
        CHECK(runtime->AllSaintsWake().generation == 4);
        clock.localMonth = 11;
        clock.localDay   = 1;
        runtime->TickWorld(clock.unixMillis);
        CHECK(runtime->AllSaintsWake().active);
        CHECK(runtime->AllSaintsWake().generation == 4);
        clock.localDay = 16;
        runtime->TickWorld(clock.unixMillis);
        CHECK_FALSE(runtime->AllSaintsWake().active);
        CHECK(runtime->AllSaintsWake().generation == 5);
        CHECK(runtime->PublicZoneWeather(133) == normal);
        CHECK(runtime->PublicZoneMusic(133, false) == 10);
        CHECK(runtime->PublicZoneMusic(133, true) == 11);

        Mode(AllSaintsWakeMode::On);
        runtime->TickWorld(clock.unixMillis);
        CHECK(runtime->AllSaintsWake().active);
        CHECK_FALSE(runtime->AllSaintsWake().night);
        CHECK(runtime->AllSaintsWake().generation == 6);
        Mode(AllSaintsWakeMode::Off);
        runtime->TickWorld(clock.unixMillis);
        CHECK_FALSE(runtime->AllSaintsWake().active);
        CHECK(runtime->AllSaintsWake().generation == 7);
        runtime->TickWorld(clock.unixMillis);
        CHECK(runtime->AllSaintsWake().generation == 7);
        CHECK(runtime->PublicZoneWeather(133) == normal);

        Mode(AllSaintsWakeMode::On);
        runtime->TickWorld(clock.unixMillis);
        runtime->StopAllSaintsWake();
        CHECK_FALSE(runtime->AllSaintsWake().active);
        CHECK(runtime->AllSaintsWake().generation == 9);
        CHECK(runtime->PublicZoneWeather(133) == normal);
        runtime->TickWorld(clock.unixMillis);
        CHECK_FALSE(runtime->AllSaintsWake().active);
        runtime.reset();
        runtime = std::make_unique<SeededMapRuntime>(zones, luaRuntime, [&]()
                                                     {
                                                         return clock;
                                                     });
        CHECK(runtime->AllSaintsWake().active);
        CHECK(runtime->AllSaintsWake().generation == 1);
    }

    SECTION("arrival evaluates the current clock without a world tick")
    {
        bahamut::test::TestApplication app;
        AllSaintsWakeClockSample       clock{ RealMillisCeil(EorzeaClock::Hours{ 18 }), 10, 17 };
        app.Runtime().SetAllSaintsWakeClock([&]()
                                            {
                                                return clock;
                                            });
        app.Runtime().ReconcileAllSaintsWake();
        const auto                before = app.Runtime().AllSaintsWake().generation;
        bahamut::test::PlayerSpec seed;
        seed.zoneId = 133;
        app.RegisterPlayer(seed);
        bahamut::test::TestPlayer player(app, seed.sessionId);
        clock.localDay = 18;
        REQUIRE(player.Login().succeeded);
        CHECK(app.Runtime().AllSaintsWake().active);
        CHECK(app.Runtime().AllSaintsWake().generation == before + 1);
        app.Runtime().ReconcileAllSaintsWake();
        CHECK(app.Runtime().AllSaintsWake().generation == before + 1);
    }

    SECTION("setting accepts only the three named string modes")
    {
        bahamut::settings::settingsMap.erase("main.ALL_SAINTS_WAKE");
        CHECK(LoadMapSettingsFromProcessSettings().allSaintsWake == AllSaintsWakeMode::Auto);
        for (const auto mode : { AllSaintsWakeMode::Auto, AllSaintsWakeMode::On, AllSaintsWakeMode::Off })
        {
            bahamut::settings::Set("main.ALL_SAINTS_WAKE", std::string(AllSaintsWakeModeName(mode)));
            CHECK(LoadMapSettingsFromProcessSettings().allSaintsWake == mode);
        }
        bahamut::settings::Set("main.ALL_SAINTS_WAKE", std::string("ON"));
        CHECK_THROWS_WITH(LoadMapSettingsFromProcessSettings(), "main.ALL_SAINTS_WAKE must be auto, on, or off");
        bahamut::settings::Set("main.ALL_SAINTS_WAKE", true);
        CHECK_THROWS_WITH(LoadMapSettingsFromProcessSettings(), "main.ALL_SAINTS_WAKE must be auto, on, or off");
    }

    SECTION("policy validation names missing keys")
    {
        bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
        LuaHostMapRuntime     luaRuntime(host);
        REQUIRE(luaRuntime.AllSaintsWakePolicy().has_value());
        sol::state_view state(host.RawState());
        sol::table      policy = state["bahamut"]["events"]["all_saints_wake"];
        for (const auto* key : { "weatherId", "musicId" })
        {
            const sol::object saved = policy[key];
            policy[key]             = sol::nil;
            CHECK_THROWS_WITH(luaRuntime.AllSaintsWakePolicy(), Catch::Matchers::ContainsSubstring(key));
            policy[key] = saved;
        }
        sol::table cities = policy["cities"];
        sol::table city   = cities[1];
        for (const auto* key : { "zones", "layouts", "disguiseClasses", "runnerName" })
        {
            const sol::object saved = city[key];
            city[key]               = sol::nil;
            CHECK_THROWS_WITH(luaRuntime.AllSaintsWakePolicy(), Catch::Matchers::ContainsSubstring(key));
            city[key] = saved;
        }
    }

    SECTION("policy requires the answer exactly once among the candidates")
    {
        bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
        LuaHostMapRuntime     luaRuntime(host);
        REQUIRE(luaRuntime.AllSaintsWakePolicy().has_value());
        sol::state_view state(host.RawState());
        sol::table      riddles = state["bahamut"]["events"]["all_saints_wake"]["riddles"];
        for (std::size_t index = 1; index <= riddles.size(); ++index)
        {
            INFO(index);
            sol::table row    = riddles[index];
            const auto answer = row.get<std::uint32_t>(1) + 1;
            for (std::size_t candidate = 2; candidate <= 6; ++candidate)
            {
                if (row.get<std::uint32_t>(candidate) == answer)
                {
                    // Any stored position is admissible; selection does not read the array order.
                    const std::size_t other = candidate == 6 ? 2 : 6;
                    const auto        saved = row.get<std::uint32_t>(other);
                    row[candidate]          = saved;
                    row[other]              = answer;
                    CHECK(luaRuntime.AllSaintsWakePolicy().has_value());
                    row[candidate] = answer;
                    CHECK_THROWS_WITH(luaRuntime.AllSaintsWakePolicy(), Catch::Matchers::ContainsSubstring("exactly once"));
                    row[other]     = saved;
                    row[candidate] = saved;
                    CHECK_THROWS_WITH(luaRuntime.AllSaintsWakePolicy(), Catch::Matchers::ContainsSubstring("exactly once"));
                    row[candidate] = answer;
                    break;
                }
            }
        }
        CHECK(luaRuntime.AllSaintsWakePolicy().has_value());
    }

    SECTION("an unavailable local date disables even forced activation")
    {
        Mode(AllSaintsWakeMode::On);
        bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
        LuaHostMapRuntime     luaRuntime(host);
        const auto            zones = CityZones();
        SeededMapRuntime      runtime(zones, luaRuntime, []()
                                      {
                                     return AllSaintsWakeClockSample{ 0, 0, 0 };
                                      });
        CHECK_FALSE(runtime.AllSaintsWake().active);
        CHECK_FALSE(runtime.AllSaintsWake().night);
        CHECK(runtime.PublicZoneWeather(133) == runtime.NormalZoneWeather(133));
    }
}

TEST_CASE("ASW weather covers three city families", "[map][seasonal][asw][all-saints-wake]")
{
    SettingsScope settings;
    Mode(AllSaintsWakeMode::Auto);
    using bahamut::protocol::MapServerOpcode;

    SECTION("weather precedence preserves explicit content and personal owners")
    {
        CHECK(ResolveZoneWeather(8004, std::nullopt, std::nullopt, std::nullopt) == 8004);
        CHECK(ResolveZoneWeather(8004, 8027, std::nullopt, std::nullopt) == 8027);
        CHECK(ResolveZoneWeather(8004, 8027, 8005, std::nullopt) == 8005);
        CHECK(ResolveZoneWeather(8004, 8027, 8005, 8006) == 8006);
    }

    SECTION("isolated and raid definitions never acquire a seasonal override")
    {
        Mode(AllSaintsWakeMode::On);
        ZoneRegistry zones;
        for (const auto id : { 133U, 230U, 155U, 206U, 175U, 209U })
        {
            ZoneDefinition zone;
            zone.id             = id;
            zone.isIsolated     = id == 133;
            zone.isInstanceRaid = id == 155;
            REQUIRE(zones.AddZone(std::move(zone)) == ZoneRegistryError::None);
        }
        bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
        LuaHostMapRuntime     luaRuntime(host);
        SeededMapRuntime      runtime(zones, luaRuntime, []()
                                      {
                                     return AllSaintsWakeClockSample{ 0, 10, 18 };
                                      });
        CHECK(runtime.PublicZoneWeather(133) == runtime.NormalZoneWeather(133));
        CHECK(runtime.PublicZoneWeather(155) == runtime.NormalZoneWeather(155));
        for (const auto id : { 230U, 206U, 175U, 209U })
        {
            CHECK(runtime.PublicZoneWeather(id) == 8027);
        }
    }

    SECTION("public residents, late arrivals, deduplication and normal restoration")
    {
        bahamut::test::TestApplication app;
        auto&                          runtime = app.Runtime();
        AllSaintsWakeClockSample       clock{ RealMillisCeil(EorzeaClock::Hours{ 12 }), 10, 17 };
        runtime.SetAllSaintsWakeClock([&]()
                                      {
                                          return clock;
                                      });
        runtime.ReconcileAllSaintsWake();
        constexpr std::array cityIds{ 133U, 230U, 155U, 206U, 175U, 209U };
        // Scheduled normal values for the login block and the post-night block, read while the event is inactive.
        std::array<std::uint16_t, 6> scheduledLogin{};
        std::array<std::uint16_t, 6> scheduledLater{};
        for (std::size_t index = 0; index < cityIds.size(); ++index)
        {
            const bool normal     = runtime.IsNormalWeatherZone(cityIds[index]);
            scheduledLogin[index] = normal ? runtime.PublicZoneWeather(cityIds[index], clock.unixMillis) : 8004;
            scheduledLater[index] = normal ? runtime.PublicZoneWeather(cityIds[index], RealMillisCeil(EorzeaClock::Hours{ 19 })) : 8003;
        }
        std::vector<std::unique_ptr<bahamut::test::TestPlayer>> residents;
        for (const auto zoneId : cityIds)
        {
            runtime.SetNormalZoneWeather(zoneId, 8004);
            bahamut::test::PlayerSpec seed;
            seed.sessionId = 0x1000 + zoneId;
            seed.zoneId    = zoneId;
            seed.position  = kOffSeamPosition;
            seed.name      = "Decor" + std::to_string(zoneId);
            app.RegisterPlayer(seed);
            auto       player = std::make_unique<bahamut::test::TestPlayer>(app, seed.sessionId);
            const auto login  = player->Login();
            REQUIRE(login.succeeded);
            CHECK(PresentationIds(login.zoneInClientSends, MapServerOpcode::SetWeather) == std::vector<std::uint16_t>{ scheduledLogin[residents.size()] });
            REQUIRE(player->CompleteZoneIn().succeeded);
            static_cast<void>(player->DrainPendingSessionSends());
            residents.push_back(std::move(player));
        }
        bahamut::test::PlayerSpec unrelated;
        unrelated.sessionId = 0x2000;
        unrelated.zoneId    = 131;
        unrelated.name      = "DecorOther";
        app.RegisterPlayer(unrelated);
        bahamut::test::TestPlayer outsider(app, unrelated.sessionId);
        REQUIRE(outsider.Login().succeeded);
        REQUIRE(outsider.CompleteZoneIn().succeeded);
        static_cast<void>(outsider.DrainPendingSessionSends());

        clock.localDay = 18;
        runtime.TickWorld(clock.unixMillis);
        for (const auto& player : residents)
        {
            const auto sends = player->DrainPendingSessionSends();
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetWeather) == std::vector<std::uint16_t>{ 8027 });
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ 75 });
        }
        CHECK(PresentationIds(outsider.DrainPendingSessionSends().clientSends, MapServerOpcode::SetWeather).empty());
        CHECK(runtime.PublicZoneWeather(131) == runtime.NormalZoneWeather(131));

        for (const auto zoneId : cityIds)
        {
            bahamut::test::PlayerSpec late;
            late.sessionId = 0x3000 + zoneId;
            late.zoneId    = zoneId;
            late.position  = kOffSeamPosition;
            late.name      = "DecorLate" + std::to_string(zoneId);
            app.RegisterPlayer(late);
            bahamut::test::TestPlayer player(app, late.sessionId);
            const auto                login = player.Login();
            REQUIRE(login.succeeded);
            CHECK(PresentationIds(login.zoneInClientSends, MapServerOpcode::SetWeather) == std::vector<std::uint16_t>{ 8027 });
            CHECK(PresentationIds(login.zoneInClientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ 75 });
        }
        runtime.TickWorld(clock.unixMillis + 1);
        clock.unixMillis = RealMillisCeil(EorzeaClock::Hours{ 19 });
        runtime.TickWorld(clock.unixMillis);
        CHECK(runtime.AllSaintsWake().night);
        for (const auto& player : residents)
        {
            const auto sends = player->DrainPendingSessionSends();
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetWeather).empty());
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetMusic).empty());
        }
        for (const auto zoneId : cityIds)
        {
            runtime.SetNormalZoneWeather(zoneId, 8003);
            CHECK(runtime.PublicZoneWeather(zoneId) == 8027);
        }
        for (const auto& player : residents)
        {
            CHECK(PresentationIds(player->DrainPendingSessionSends().clientSends, MapServerOpcode::SetWeather).empty());
        }
        Mode(AllSaintsWakeMode::Off);
        runtime.TickWorld(clock.unixMillis);
        for (std::size_t index = 0; index < residents.size(); ++index)
        {
            const auto sends = residents[index]->DrainPendingSessionSends();
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetWeather) == std::vector<std::uint16_t>{ scheduledLater[index] });
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetMusic) ==
                  std::vector<std::uint16_t>{ runtime.PublicZoneMusic(cityIds[index], false) });
        }
        runtime.TickWorld(clock.unixMillis + 1);
        for (const auto& player : residents)
        {
            CHECK(PresentationIds(player->DrainPendingSessionSends().clientSends, MapServerOpcode::SetWeather).empty());
        }
    }

    SECTION("public changes preserve private instances and explicit presentation")
    {
        Mode(AllSaintsWakeMode::Off);
        bahamut::test::TestApplication app;
        auto&                          runtime = app.Runtime();
        UnscheduleNormalWeather(runtime);
        runtime.SetAllSaintsWakeClock([]()
                                      {
                                          return AllSaintsWakeClockSample{ 0, 10, 18 };
                                      });
        std::vector<std::unique_ptr<bahamut::test::TestPlayer>> residents;
        for (std::uint32_t index = 0; index < 7; ++index)
        {
            bahamut::test::PlayerSpec seed;
            seed.sessionId = 0x4000 + index;
            seed.zoneId    = 133;
            seed.name      = "DecorScope" + std::to_string(index);
            app.RegisterPlayer(seed);
            auto player = std::make_unique<bahamut::test::TestPlayer>(app, seed.sessionId);
            REQUIRE(player->Login().succeeded);
            REQUIRE(player->CompleteZoneIn().succeeded);
            residents.push_back(std::move(player));
        }
        auto* personal = runtime.Sessions().GetSession(0x4000);
        REQUIRE(personal != nullptr);
        REQUIRE(runtime.SetWeather(0x4000, personal->character->id, 8006).Succeeded());
        REQUIRE(runtime.SetMusic(0x4000, personal->character->id, 12, 1).Succeeded());
        auto* content = runtime.Sessions().GetSession(0x4001);
        REQUIRE(content != nullptr);
        content->presentationZoneId                                                = 133;
        content->contentWeather                                                    = 8005;
        content->contentMusic                                                      = 13;
        runtime.Sessions().GetSession(0x4002)->character->currentPrivateArea       = "DecorPrivate";
        runtime.Sessions().GetSession(0x4003)->character->currentContentInstanceId = 42;
        runtime.Sessions().GetSession(0x4004)->battleMusicPlaying                  = true;
        MapDirectorState leveDirector;
        leveDirector.guildleve.emplace();
        runtime.Sessions().GetSession(0x4006)->directors.push_back(std::move(leveDirector));
        const auto privateWeather = runtime.SetWeatherZoneWide(0x4002, 8007);
        REQUIRE(privateWeather.Succeeded());
        // With the event off the zone-wide command still reaches every resident with the commanded weather.
        CHECK(privateWeather.clientSends.size() == residents.size());
        CHECK(PresentationIds(privateWeather.clientSends, MapServerOpcode::SetWeather) == std::vector<std::uint16_t>(residents.size(), 8007));
        CHECK(runtime.NormalZoneWeather(133) == 8007);
        for (const auto& player : residents)
        {
            static_cast<void>(player->DrainPendingSessionSends());
        }
        Mode(AllSaintsWakeMode::On);
        runtime.ReconcileAllSaintsWake();
        for (std::size_t index = 0; index < residents.size(); ++index)
        {
            const auto sends = residents[index]->DrainPendingSessionSends();
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetWeather).size() == (index >= 4 ? 1U : 0U));
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetMusic).size() == (index == 5 ? 1U : 0U));
        }
        Mode(AllSaintsWakeMode::Off);
        runtime.ReconcileAllSaintsWake();
        for (std::size_t index = 0; index < 4; ++index)
        {
            const auto sends = residents[index]->DrainPendingSessionSends();
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetWeather).empty());
            CHECK(PresentationIds(sends.clientSends, MapServerOpcode::SetMusic).empty());
        }
        CHECK(PresentationIds(residents[6]->DrainPendingSessionSends().clientSends, MapServerOpcode::SetMusic).empty());
        CHECK(personal->personalWeather == 8006);
        CHECK(content->contentWeather == 8005);
    }
}

TEST_CASE("ASW music returns follow seasonal composition", "[map][seasonal][asw][all-saints-wake]")
{
    SettingsScope settings;
    Mode(AllSaintsWakeMode::Auto);
    using bahamut::protocol::MapServerOpcode;

    SECTION("battle end restores event music and normal music after release")
    {
        bahamut::test::PlayerSpec seed;
        seed.zoneId            = 133;
        auto         character = bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(seed));
        ZoneRegistry zones;
        const auto   cities = CityZones();
        for (auto zone : cities.Zones())
        {
            if (zone.id == 133)
            {
                // City definitions have no battle track; exercise the return owner there.
                zone.battleMusic = 21;
            }
            REQUIRE(zones.AddZone(std::move(zone)) == ZoneRegistryError::None);
        }
        bahamut::lua::LuaHost    host(std::filesystem::current_path() / "scripts");
        LuaHostMapRuntime        luaRuntime(host);
        AllSaintsWakeClockSample clock{ 1000, 10, 18 };
        SeededMapRuntime         runtime(zones, luaRuntime, [&]()
                                         {
                                     return clock;
                                         });
        REQUIRE(runtime.Sessions().ApplySessionBegin({ seed.sessionId, true }, zones).Succeeded());
        auto* session = runtime.Sessions().GetSession(seed.sessionId);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        session->zoneInComplete = true;
        const auto* zone        = runtime.Zones().GetZone(133);
        REQUIRE(zone != nullptr);
        static_cast<void>(runtime.DrainPendingSessionSends(seed.sessionId));

        REQUIRE(runtime.SetMusic(seed.sessionId, session->character->id, 83, 4).Succeeded());
        session->battleMusicZoneId  = 133;
        session->battleMusicPlaying = true;
        runtime.TickCombat(1000);
        CHECK(PresentationIds(runtime.DrainPendingSessionSends(seed.sessionId), MapServerOpcode::SetMusic).empty());
        runtime.TickCombat(2500);
        CHECK(PresentationIds(runtime.DrainPendingSessionSends(seed.sessionId), MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ 75 });
        CHECK(session->personalMusic == 83);

        session->battleMusicPlaying = true;
        clock                       = { 3000, 11, 16 };
        runtime.TickWorld(3000);
        CHECK(PresentationIds(runtime.DrainPendingSessionSends(seed.sessionId), MapServerOpcode::SetMusic).empty());
        runtime.TickCombat(3000);
        runtime.TickCombat(4500);
        CHECK(PresentationIds(runtime.DrainPendingSessionSends(seed.sessionId), MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ zone->dayMusic });
        CHECK_FALSE(session->battleMusicPlaying);
        CHECK(session->personalMusic == 83);
    }

    for (const bool replacesWait : { false, true })
    {
        DYNAMIC_SECTION((replacesWait ? "fresh event crafting cleanup releases music ownership" : "crafting event end releases music ownership"))
        {
            bahamut::test::TestApplication app;
            bahamut::test::PlayerSpec      seed;
            seed.zoneId = 133;
            app.RegisterPlayer(seed);
            bahamut::test::TestPlayer player(app, seed.sessionId);
            REQUIRE(player.Login().succeeded);
            REQUIRE(player.CompleteZoneIn().succeeded);
            auto& runtime = app.Runtime();
            auto* session = runtime.Sessions().GetSession(seed.sessionId);
            REQUIRE(session != nullptr);
            const auto* zone = runtime.Zones().GetZone(133);
            REQUIRE(zone != nullptr);

            for (const bool active : { true, false })
            {
                app.SetAllSaintsWakeClock(active ? AllSaintsWakeClockSample{ 1000, 10, 18 } : AllSaintsWakeClockSample{ 2000, 11, 16 });
                app.TickWorld(active ? 1000 : 2000);
                static_cast<void>(player.DrainPendingSessionSends());
                REQUIRE(runtime.SetMusic(seed.sessionId, session->character->id, 77, 1).Succeeded());
                const auto craftOwner        = kStaticActorIdBase | 22012U;
                session->currentEventOwner   = craftOwner;
                session->currentEventType    = 2;
                session->currentEventName    = "craftTime";
                const std::uint16_t expected = active ? 75 : zone->dayMusic;
                if (replacesWait)
                {
                    MapEventCoroutineWait wait;
                    wait.coroutineId                 = 0xD35;
                    wait.actorId                     = session->character->id;
                    wait.eventOwner                  = craftOwner;
                    wait.eventType                   = 2;
                    wait.eventName                   = "craftTime";
                    wait.waitKind                    = MapCoroutineWaitKind::Time;
                    wait.waitSeconds                 = 3.0;
                    session->backgroundCoroutineWait = wait;
                    const auto result                = player.StartEvent(MakeNpcActorId(133, 8), "freshNPCevent", 51);
                    REQUIRE(result.succeeded);
                    CHECK(PresentationIds(result.clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ expected });
                    CHECK_FALSE(session->backgroundCoroutineWait.has_value());
                }
                else
                {
                    const auto result = runtime.EndCurrentEvent(seed.sessionId);
                    REQUIRE(result.Succeeded());
                    CHECK(PresentationIds(result.clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ expected });
                }
                CHECK_FALSE(session->personalMusic.has_value());
                app.SetAllSaintsWakeClock(active ? AllSaintsWakeClockSample{ 2000, 11, 16 } : AllSaintsWakeClockSample{ 3000, 10, 18 });
                app.TickWorld(active ? 2000 : 3000);
                const std::uint16_t nextMusic = active ? zone->dayMusic : 75;
                CHECK(PresentationIds(player.DrainPendingSessionSends().clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ nextMusic });
            }
        }
    }

    SECTION("ChocoboRideCommand dismount resets composed music ownership")
    {
        bahamut::test::TestApplication app;
        app.SetAllSaintsWakeClock({ 1000, 10, 18 });
        app.TickWorld(1000);
        bahamut::test::PlayerSpec seed;
        seed.zoneId  = 133;
        seed.gmLevel = 3;
        app.RegisterPlayer(seed);
        bahamut::test::TestPlayer player(app, seed.sessionId);
        REQUIRE(player.Login().succeeded);
        REQUIRE(player.CompleteZoneIn().succeeded);
        auto* session = app.Runtime().Sessions().GetSession(seed.sessionId);
        REQUIRE(session != nullptr);
        const auto* zone = app.Runtime().Zones().GetZone(133);
        REQUIRE(zone != nullptr);
        static_cast<void>(player.DrainPendingSessionSends());

        const auto explicitChange = player.SendChat("!setmusic 4 " + std::to_string(zone->dayMusic));
        REQUIRE(explicitChange.succeeded);
        CHECK(PresentationIds(explicitChange.clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ zone->dayMusic });
        CHECK(session->personalMusic == zone->dayMusic);
        // City riding is forbidden. Use the GM command for the dismount fixture.
        REQUIRE(player.SendChat("!mount chocobo").succeeded);
        REQUIRE(session->character->chocobo.mountState == kCharacterMountStateChocobo);
        const auto activeReset = player.StartEvent(session->character->id, "commandContent", 0, kStaticActorIdBase | 12015U);
        REQUIRE(activeReset.succeeded);
        CHECK(PresentationIds(activeReset.clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ 75 });
        CHECK_FALSE(session->personalMusic.has_value());

        app.SetAllSaintsWakeClock({ 2000, 11, 16 });
        app.TickWorld(2000);
        CHECK(PresentationIds(player.DrainPendingSessionSends().clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ zone->dayMusic });
        REQUIRE(player.SendChat("!mount chocobo").succeeded);
        REQUIRE(session->character->chocobo.mountState == kCharacterMountStateChocobo);
        const auto normalReset = player.StartEvent(session->character->id, "commandContent", 0, kStaticActorIdBase | 12015U);
        REQUIRE(normalReset.succeeded);
        CHECK(PresentationIds(normalReset.clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ zone->dayMusic });
        CHECK_FALSE(session->personalMusic.has_value());

        const auto personal = player.SendChat("!setmusic 4 83");
        REQUIRE(personal.succeeded);
        CHECK(PresentationIds(personal.clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ 83 });
        app.SetAllSaintsWakeClock({ 3000, 10, 18 });
        app.TickWorld(3000);
        CHECK(PresentationIds(player.DrainPendingSessionSends().clientSends, MapServerOpcode::SetMusic).empty());
        CHECK(session->personalMusic == 83);
    }
}

TEST_CASE("ASW zone-in preserves music mode and loading updates", "[map][seasonal][asw][all-saints-wake]")
{
    SettingsScope settings;
    Mode(AllSaintsWakeMode::Auto);
    using bahamut::protocol::MapServerOpcode;
    for (const bool activeAtArrival : { false, true })
    {
        DYNAMIC_SECTION("event active at arrival: " << activeAtArrival)
        {
            bahamut::test::TestApplication app;
            app.SetAllSaintsWakeClock(activeAtArrival ? AllSaintsWakeClockSample{ 0, 10, 18 } : AllSaintsWakeClockSample{ 0, 10, 17 });
            app.TickWorld(0);
            auto& runtime = app.Runtime();
            for (const auto zoneId : { 133U, 230U, 155U, 206U, 175U, 209U })
            {
                runtime.SetNormalZoneWeather(zoneId, 8004);
                bahamut::test::PlayerSpec seed;
                seed.sessionId = 0x8000 + zoneId;
                seed.zoneId    = zoneId;
                seed.position  = kOffSeamPosition;
                seed.name      = "DecorLoading" + std::to_string(zoneId);
                app.RegisterPlayer(seed);
                bahamut::test::TestPlayer player(app, seed.sessionId);
                const auto                login = player.Login();
                REQUIRE(login.succeeded);
                const auto* zone = runtime.Zones().GetZone(zoneId);
                REQUIRE(zone != nullptr);
                const std::uint16_t arrivalMusic = activeAtArrival ? 75 : zone->dayMusic;
                CHECK(PresentationIds(login.zoneInClientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ arrivalMusic });
                for (const auto& packet : login.zoneInClientSends)
                {
                    if (packet.opcode == static_cast<std::uint16_t>(MapServerOpcode::SetMusic))
                    {
                        REQUIRE(packet.payload.size() >= 3);
                        CHECK(packet.payload[2] == 0x01);
                    }
                }
                auto* session = runtime.Sessions().GetSession(seed.sessionId);
                REQUIRE(session != nullptr);
                CHECK_FALSE(session->zoneInComplete);
                REQUIRE(session->pendingZoneIn.has_value());
                static_cast<void>(player.DrainPendingSessionSends());

                app.SetAllSaintsWakeClock(activeAtArrival ? AllSaintsWakeClockSample{ 1000, 11, 16 } : AllSaintsWakeClockSample{ 1000, 10, 18 });
                app.TickWorld(1000);
                const auto correction = player.DrainPendingSessionSends();
                // The event has ended by now when active at arrival, so the explicit time reads the normal schedule.
                const std::uint16_t normalAfterCorrection = runtime.IsNormalWeatherZone(zoneId) ? runtime.PublicZoneWeather(zoneId, 1000) : std::uint16_t{ 8004 };
                CHECK(PresentationIds(correction.clientSends, MapServerOpcode::SetWeather) == std::vector<std::uint16_t>{ activeAtArrival ? normalAfterCorrection : std::uint16_t{ 8027 } });
                const std::uint16_t correctedMusic = activeAtArrival ? zone->dayMusic : 75;
                CHECK(PresentationIds(correction.clientSends, MapServerOpcode::SetMusic) == std::vector<std::uint16_t>{ correctedMusic });
                REQUIRE(player.CompleteZoneIn().succeeded);
                app.TickWorld(1001);
                const auto steady = player.DrainPendingSessionSends();
                CHECK(PresentationIds(steady.clientSends, MapServerOpcode::SetWeather).empty());
                CHECK(PresentationIds(steady.clientSends, MapServerOpcode::SetMusic).empty());

                app.SetAllSaintsWakeClock(activeAtArrival ? AllSaintsWakeClockSample{ 2000, 10, 18 } : AllSaintsWakeClockSample{ 2000, 10, 17 });
                app.TickWorld(2000);
            }
        }
    }
}

TEST_CASE("ASW private weather remains inheritable", "[map][seasonal][asw][all-saints-wake]")
{
    SettingsScope settings;
    using bahamut::protocol::MapServerOpcode;
    for (const auto mode : { AllSaintsWakeMode::Off, AllSaintsWakeMode::On })
    {
        for (const bool scheduled : { false, true })
        {
            DYNAMIC_SECTION("mode: " << AllSaintsWakeModeName(mode) << ", scheduled: " << scheduled)
            {
                Mode(mode);
                bahamut::test::TestApplication app;
                if (!scheduled)
                {
                    UnscheduleNormalWeather(app.Runtime());
                }
                CHECK(app.Runtime().IsNormalWeatherZone(133) == scheduled);
                bahamut::test::PlayerSpec source;
                source.zoneId                 = 133;
                source.currentPrivateArea     = "DecorPrivate";
                source.currentPrivateAreaType = 1;
                app.RegisterPlayer(source);
                bahamut::test::TestPlayer owner(app, source.sessionId);
                REQUIRE(owner.Login().succeeded);
                REQUIRE(owner.CompleteZoneIn().succeeded);
                REQUIRE(app.Runtime().SetWeatherZoneWide(source.sessionId, 8007).Succeeded());

                auto late      = source;
                late.sessionId = 0x8100;
                late.name      = "DecorPrivateLate";
                app.RegisterPlayer(late);
                bahamut::test::TestPlayer arrival(app, late.sessionId);
                const auto                login = arrival.Login();
                REQUIRE(login.succeeded);
                CHECK(PresentationIds(login.zoneInClientSends, MapServerOpcode::SetWeather) == std::vector<std::uint16_t>{ 8007 });
            }
        }
    }
}

TEST_CASE("ASW scheduled private weather stays scoped and expires", "[map][seasonal][asw][all-saints-wake]")
{
    SettingsScope settings;
    using bahamut::protocol::MapServerOpcode;
    for (const auto mode : { AllSaintsWakeMode::Off, AllSaintsWakeMode::On })
    {
        DYNAMIC_SECTION("mode: " << AllSaintsWakeModeName(mode))
        {
            Mode(mode);
            bahamut::test::TestApplication app;
            app.SetAllSaintsWakeClock({ 0, 10, 18 });
            app.TickWorld(0);
            auto& runtime = app.Runtime();
            REQUIRE(runtime.IsNormalWeatherZone(133));
            const auto login = [&](const std::uint32_t id, const std::uint32_t zoneId, const std::optional<std::string>& area, const std::uint32_t type, const std::uint16_t expected)
            {
                bahamut::test::PlayerSpec seed;
                seed.sessionId              = id;
                seed.zoneId                 = zoneId;
                seed.name                   = "PrivateWeather" + std::to_string(id);
                seed.currentPrivateArea     = area;
                seed.currentPrivateAreaType = type;
                app.RegisterPlayer(seed);
                auto       player = std::make_unique<bahamut::test::TestPlayer>(app, id);
                const auto result = player->Login();
                REQUIRE(result.succeeded);
                CHECK(PresentationIds(result.zoneInClientSends, MapServerOpcode::SetWeather) == std::vector<std::uint16_t>{ expected });
                REQUIRE(player->CompleteZoneIn().succeeded);
                static_cast<void>(player->DrainPendingSessionSends());
                return player;
            };
            const auto end = [&](const std::uint32_t id)
            {
                bahamut::ipc::SessionEnd request{ id };
                request.worldRegistrationGeneration = runtime.Sessions().GetSession(id)->worldRegistrationGeneration;
                REQUIRE(runtime.ProcessSessionEnd(request).Succeeded());
                REQUIRE(runtime.Sessions().GetSession(id) == nullptr);
            };

            auto       owner        = login(0x100, 133, "DecorPrivate", 1, ArrivalWeatherId());
            const auto publicBefore = runtime.PublicZoneWeather(133);
            const auto command      = runtime.SetWeatherZoneWide(owner->SessionId(), 8007);
            REQUIRE(command.Succeeded());
            REQUIRE(command.clientSends.size() == 1);
            CHECK(command.clientSends.front().header.targetId == owner->SessionId());
            CHECK(runtime.PublicZoneWeather(133) == publicBefore);

            SECTION("public changes preserve private instances and explicit presentation")
            {
                auto       late         = login(0x8100, 133, "DecorPrivate", 1, 8007);
                auto       other        = login(0x8200, 133, "OtherPrivate", 1, ArrivalWeatherId());
                auto       person       = login(0x8300, 133, std::nullopt, 0, publicBefore);
                auto       content      = login(0x8400, 133, std::nullopt, 0, publicBefore);
                const auto otherCommand = runtime.SetWeatherZoneWide(other->SessionId(), 8005);
                REQUIRE(otherCommand.Succeeded());
                REQUIRE(otherCommand.clientSends.size() == 1);
                CHECK(otherCommand.clientSends.front().header.targetId == other->SessionId());
                auto* personalSession = runtime.Sessions().GetSession(person->SessionId());
                auto* contentSession  = runtime.Sessions().GetSession(content->SessionId());
                REQUIRE(runtime.SetWeather(person->SessionId(), personalSession->character->id, 8006).Succeeded());
                contentSession->contentWeather = 8017;
                runtime.SetNormalZoneWeather(133, 8004);
                Mode(mode == AllSaintsWakeMode::On ? AllSaintsWakeMode::Off : AllSaintsWakeMode::On);
                runtime.ReconcileAllSaintsWake();
                for (auto* player : { owner.get(), late.get(), other.get(), content.get() })
                {
                    CHECK(PresentationIds(player->DrainPendingSessionSends().clientSends, MapServerOpcode::SetWeather).empty());
                }
                // Scheduled public changes reset a public player's personal weather; private areas are untouched.
                CHECK(runtime.SessionZoneWeather(*personalSession, 133) == runtime.PublicZoneWeather(133));
                CHECK(runtime.SessionZoneWeather(*contentSession, 133) == 8017);
                CHECK(runtime.SessionZoneWeather(*runtime.Sessions().GetSession(owner->SessionId()), 133) == 8007);
                CHECK(runtime.SessionZoneWeather(*runtime.Sessions().GetSession(other->SessionId()), 133) == 8005);
                const auto publicCommand = runtime.SetWeatherZoneWide(person->SessionId(), 8004);
                REQUIRE(publicCommand.Succeeded());
                CHECK(std::none_of(publicCommand.clientSends.begin(), publicCommand.clientSends.end(), [&](const auto& packet)
                                   {
                                       return packet.header.targetId == owner->SessionId() || packet.header.targetId == late->SessionId() || packet.header.targetId == other->SessionId();
                                   }));
                auto later      = login(0x8500, 133, "DecorPrivate", 1, 8007);
                auto otherLater = login(0x8600, 133, "OtherPrivate", 1, 8005);
            }

            SECTION("area identity includes zone name type and content instance")
            {
                auto  publicPlayer                          = login(0x8100, 133, std::nullopt, 0, publicBefore);
                auto  otherName                             = login(0x8200, 133, "OtherPrivate", 1, ArrivalWeatherId());
                auto  otherType                             = login(0x8300, 133, "DecorPrivate", 2, ArrivalWeatherId());
                auto  otherZone                             = login(0x8400, 155, "DecorPrivate", 1, ArrivalWeatherId());
                auto* source                                = runtime.Sessions().GetSession(owner->SessionId());
                source->character->currentContentInstanceId = 42;
                REQUIRE(runtime.SetWeatherZoneWide(owner->SessionId(), 8007).Succeeded());
                auto  otherInstance                           = login(0x8500, 133, "DecorPrivate", 1, ArrivalWeatherId());
                auto* receiver                                = runtime.Sessions().GetSession(otherInstance->SessionId());
                receiver->character->currentContentInstanceId = 43;
                CHECK(runtime.SessionZoneWeather(*receiver, 133) == ArrivalWeatherId());
                receiver->character->currentContentInstanceId = 42;
                CHECK(runtime.SessionZoneWeather(*receiver, 133) == 8007);
                CHECK(runtime.PublicZoneWeather(133) == publicBefore);
            }

            SECTION("content participation without a private area never reaches public arrivals")
            {
                auto  participant             = login(0x8100, 133, std::nullopt, 0, publicBefore);
                auto* session                 = runtime.Sessions().GetSession(participant->SessionId());
                session->contentParticipation = bahamut::map::MapContentParticipation{};
                REQUIRE(runtime.SetWeatherZoneWide(participant->SessionId(), 8006).Succeeded());
                auto arrival = login(0x8200, 133, std::nullopt, 0, publicBefore);
                CHECK(runtime.SessionZoneWeather(*runtime.Sessions().GetSession(arrival->SessionId()), 133) == publicBefore);
            }

            SECTION("inheritance outlives the sender and expires with the last member")
            {
                auto late = login(0x8100, 133, "DecorPrivate", 1, 8007);
                end(owner->SessionId());
                auto later = login(0x8200, 133, "DecorPrivate", 1, 8007);
                end(late->SessionId());
                end(later->SessionId());
                // Reuse before a world tick must not revive the empty area's presentation.
                auto reused = login(0x8300, 133, "DecorPrivate", 1, ArrivalWeatherId());
            }
        }
    }
}

namespace
{

class AllSaintsWakeFault final : public bahamut::db::Database
{
public:
    explicit AllSaintsWakeFault(bahamut::db::Database& production)
    : production_(production)
    {
    }

    bool                  failItem   = false;
    bool                  loseCommit = false;
    bool                  failRead   = false;
    std::function<void()> afterCommit;

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& sql, const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (sql == kInsertServerItemSql && std::exchange(failItem, false))
        {
            bahamut::db::detail::SetLastErrorNumber(1);
            return nullptr;
        }
        if (sql == kLockCharacterRowSql && failRead)
        {
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        auto result = production_.Execute(sql, params);
        if (sql == "COMMIT" && result && std::exchange(loseCommit, false))
        {
            if (afterCommit)
            {
                std::exchange(afterCommit, {})();
            }
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        return result;
    }

    std::string GetVersion() override
    {
        return production_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_.GetDriverVersion();
    }

private:
    bahamut::db::Database& production_;
};

std::uint32_t SeasonalItemCount(const CharacterCore& character, const std::uint32_t itemId)
{
    std::uint32_t count = 0;
    for (const auto& package : character.itemPackages)
    {
        for (const auto& item : package.items)
        {
            if (item.itemId == itemId)
            {
                count += item.quantity;
            }
        }
    }
    return count;
}

AllSaintsWakeRequest SeasonalRequest(bahamut::test::TestApplication& app, bahamut::test::TestPlayer& player, const std::uint32_t actorId)
{
    auto& runtime = app.Runtime();
    auto* session = runtime.Sessions().GetSession(player.SessionId());
    REQUIRE(session);
    player.SeedCurrentEvent(actorId, "talkDefault", 1);
    session->currentEventTriggerActor = actorId;
    AllSaintsWakeRequest request;
    request.sessionId          = session->sessionId;
    request.characterId        = session->character->id;
    request.sessionGeneration  = session->registrationGeneration;
    request.instanceGeneration = std::max<std::uint64_t>(session->zoneInArrivalCount, 1);
    request.zoneId             = session->zoneId;
    request.actorId            = actorId;
    request.eventGeneration    = runtime.AllSaintsWake().generation;
    // Discover the runtime stamp through its authority predicate, without assuming spawn order.
    for (request.actorGeneration = 1; request.actorGeneration < kAllSaintsWakeCityActorNumberCount; ++request.actorGeneration)
    {
        if (runtime.IsCurrentAllSaintsWakeActor(request))
        {
            break;
        }
    }
    REQUIRE(runtime.IsCurrentAllSaintsWakeActor(request));
    const auto inspected = runtime.ApplyAllSaintsWakeOperation(request);
    INFO(inspected.refusal);
    REQUIRE(inspected.applied);
    request.interactionGeneration = inspected.claimId;
    request.questIdentity         = inspected.questIdentity;
    return request;
}

} // namespace

TEST_CASE("ASW answer retains its dispatch actor lookup", "[map][seasonal][asw][all-saints-wake]")
{
    using bahamut::lua::LuaHandleKey;
    using bahamut::lua::LuaHandleValue;
    MapSession session;
    session.sessionId              = 0x15000;
    session.registrationGeneration = 1;
    session.zoneId                 = 230;
    session.character.emplace();
    session.character->id = session.sessionId;
    MapLuaStaticActorEntry imp;
    imp.actorId        = MakeNpcActorId(session.zoneId, kAllSaintsWakeActorNumberBase + 1);
    imp.actorName      = "Halloween_Imp";
    imp.actorClassId   = 1001792;
    imp.sourceIdentity = 1;
    std::vector<MapLuaStaticActorEntry> actors{ imp };
    std::vector<MapLuaStaticActorEntry> replacedActors;
    MapLuaDispatchContext               context{ session, session.zoneId, 1, 0, {}, actors, {}, {}, std::nullopt };
    std::vector<AllSaintsWakeOperation> calls;
    context.allSaintsWakeHandler = [&](const AllSaintsWakeRequest& request)
    {
        calls.push_back(request.operation);
        if (request.operation == AllSaintsWakeOperation::AnswerImp)
        {
            // Keep the replaced storage readable so a stale span fails deterministically.
            replacedActors.swap(actors);
            replacedActors.front().sourceIdentity = 2;
            actors.push_back(imp);
        }
        AllSaintsWakeResult result;
        result.applied = true;
        return result;
    };
    MapLuaHandleResolver resolver(std::move(context));
    const auto           actorKey = LuaHandleKey::Entity({ imp.actorId });
    const auto           identity = resolver.HandleIdentity(actorKey);
    REQUIRE(identity.has_value());
    const auto claimStatus = LuaHandleValue::Table({ { "eventGeneration", 1.0 }, { "actorGeneration", 1.0 }, { "sessionGeneration", 1.0 }, { "instanceGeneration", 1.0 }, { "interaction", 1.0 }, { "claimId", 1.0 }, { "questIdentity", "quest" } });
    for (const auto* operation : { "answerImp", "releaseImp" })
    {
        const std::array<LuaHandleValue, 4> arguments{
            LuaHandleValue::Reference(actorKey, {}, *identity), operation, claimStatus, 0.0
        };
        const auto result = resolver.CallEntityMethod({ session.character->id }, "allSaintsWake", arguments);
        REQUIRE(result.has_value());
        REQUIRE(result->AsTable() != nullptr);
        CHECK(std::get<bool>(result->AsTable()->fields.at("applied").value));
        CHECK(resolver.HandleIdentity(actorKey) == identity);
    }
    CHECK(calls == std::vector<AllSaintsWakeOperation>{ AllSaintsWakeOperation::AnswerImp, AllSaintsWakeOperation::ReleaseImp });
}

TEST_CASE("ASW prize retains its dispatch player and actor lookups", "[map][seasonal][asw][all-saints-wake]")
{
    using bahamut::lua::LuaCallbackActorLookupEntry;
    using bahamut::lua::LuaHandleKey;
    using bahamut::lua::LuaHandleValue;
    MapSession session;
    session.sessionId              = 0x15001;
    session.registrationGeneration = 1;
    session.zoneId                 = 230;
    session.character.emplace();
    session.character->id = session.sessionId;
    MapLuaStaticActorEntry runner;
    runner.actorId        = MakeNpcActorId(session.zoneId, kAllSaintsWakeActorNumberBase);
    runner.actorName      = "Ursielle";
    runner.actorClassId   = 1001789;
    runner.sourceIdentity = 1;
    LuaCallbackActorLookupEntry other;
    other.actorId        = 0x15002;
    other.name           = "PrizeViewer";
    other.sourceIdentity = 1;
    std::vector<MapLuaStaticActorEntry>      actors{ runner };
    std::vector<MapLuaStaticActorEntry>      replacedActors;
    std::vector<LuaCallbackActorLookupEntry> players{ other };
    std::vector<LuaCallbackActorLookupEntry> replacedPlayers;
    MapLuaDispatchContext                    context{ session, session.zoneId, 1, 0, {}, actors, players, {}, std::nullopt };
    bool                                     exchanged = false;
    context.allSaintsWakeHandler                       = [&](const AllSaintsWakeRequest& request)
    {
        REQUIRE(request.operation == AllSaintsWakeOperation::ExchangePrize);
        // Retain the replaced allocations so stale spans fail without an allocator-dependent crash.
        replacedActors.swap(actors);
        replacedActors.front().sourceIdentity = 2;
        actors.push_back(runner);
        replacedPlayers.swap(players);
        replacedPlayers.front().sourceIdentity = 2;
        replacedPlayers.front().name           = "ReplacedViewer";
        players.push_back(other);
        exchanged = true;
        AllSaintsWakeResult result;
        result.applied = true;
        return result;
    };
    MapLuaHandleResolver resolver(std::move(context));
    const auto           runnerKey      = LuaHandleKey::Entity({ runner.actorId });
    const auto           playerKey      = LuaHandleKey::Entity({ other.actorId });
    const auto           runnerIdentity = resolver.HandleIdentity(runnerKey);
    const auto           playerIdentity = resolver.HandleIdentity(playerKey);
    REQUIRE(runnerIdentity.has_value());
    REQUIRE(playerIdentity.has_value());
    const auto                          claimStatus = LuaHandleValue::Table({ { "eventGeneration", 1.0 }, { "actorGeneration", 1.0 }, { "sessionGeneration", 1.0 }, { "instanceGeneration", 1.0 }, { "interaction", 1.0 }, { "questIdentity", "quest" } });
    const std::array<LuaHandleValue, 4> arguments{
        LuaHandleValue::Reference(runnerKey, {}, *runnerIdentity), "exchangePrize", claimStatus, 11.0
    };
    const auto result = resolver.CallEntityMethod({ session.character->id }, "allSaintsWake", arguments);
    REQUIRE(result.has_value());
    REQUIRE(result->AsTable() != nullptr);
    CHECK(std::get<bool>(result->AsTable()->fields.at("applied").value));
    CHECK(exchanged);
    CHECK(resolver.HandleIdentity(runnerKey) == runnerIdentity);
    CHECK(resolver.HandleIdentity(playerKey) == playerIdentity);
    const auto viewer = resolver.ResolveEntity({ other.actorId });
    REQUIRE(viewer.has_value());
    REQUIRE(viewer->AsTable() != nullptr);
    CHECK(std::get<std::string>(viewer->AsTable()->fields.at("actorName").value) == other.name);
}

TEST_CASE("ASW settlement survives contention and failure", "[map][seasonal][asw][database][all-saints-wake]")
{
    using namespace bahamut::test;
    SettingsScope   settings;
    TestApplication app{ ProductionMapStaticData() };
    const auto      baseline = app.ActorSpawnCount();
    const auto      now      = RealMillisCeil(EorzeaClock::Hours{ 19 });
    app.SetAllSaintsWakeClock({ now, 10, 18 });
    Mode(AllSaintsWakeMode::On);
    app.Runtime().ReconcileAllSaintsWake();
    auto&       runtime   = app.Runtime();
    const auto& policy    = runtime.AllSaintsWakePolicy();
    const auto  addPlayer = [&](const std::uint32_t id, const std::size_t city, const bool completed = false)
    {
        PlayerSpec seed;
        seed.sessionId = id;
        seed.name      = "Settlement" + std::to_string(id);
        seed.zoneId    = policy.cities[city].impZoneId;
        seed.position  = policy.cities[city].homes[0].imp;
        seed.gmLevel   = 3;
        if (completed)
        {
            seed.completedQuests = { policy.questId };
        }
        else
        {
            seed.quests = { { policy.questId, 0 } };
        }
        app.RegisterPlayer(seed);
        auto player = std::make_unique<TestPlayer>(app, id);
        REQUIRE(player->Login().succeeded);
        REQUIRE(player->CompleteZoneIn().succeeded);
        return player;
    };
    const auto count = [&](const TestPlayer& player, const std::uint32_t item)
    {
        return SeasonalItemCount(*runtime.Sessions().GetSession(player.SessionId())->character, item);
    };
    const auto impId = [&](const std::size_t city)
    {
        return MakeNpcActorId(policy.cities[city].impZoneId, kAllSaintsWakeActorNumberBase + static_cast<std::uint32_t>(city) * kAllSaintsWakeCityActorNumberCount + 1);
    };
    const auto claimImp = [&](TestPlayer& player, const std::uint32_t actor)
    {
        auto request       = SeasonalRequest(app, player, actor);
        request.operation  = AllSaintsWakeOperation::ClaimImp;
        const auto claimed = runtime.ApplyAllSaintsWakeOperation(request);
        REQUIRE(claimed.applied);
        REQUIRE(claimed.expectedChoice >= 1);
        REQUIRE(claimed.expectedChoice <= 3);
        CHECK(claimed.choices[claimed.expectedChoice - 1] == claimed.question + 1);
        request.claimId   = claimed.claimId;
        request.operation = AllSaintsWakeOperation::AnswerImp;
        return request;
    };
    const auto overflowActorIds = [&](const std::size_t city, const std::uint32_t actorClassId)
    {
        std::vector<std::uint32_t> ids;
        const auto                 zone = policy.cities[city].impZoneId;
        for (std::uint32_t slot = policy.cities[city].impSlots + 1; slot < kAllSaintsWakeCityActorNumberCount; ++slot)
        {
            const auto           id = MakeNpcActorId(zone, kAllSaintsWakeActorNumberBase + static_cast<std::uint32_t>(city) * kAllSaintsWakeCityActorNumberCount + slot);
            AllSaintsWakeRequest probe;
            probe.zoneId          = zone;
            probe.actorId         = id;
            probe.eventGeneration = runtime.AllSaintsWake().generation;
            for (probe.actorGeneration = 1; probe.actorGeneration < kAllSaintsWakeCityActorNumberCount; ++probe.actorGeneration)
            {
                // Replacement imps can occupy the same actor-number range as baskets.
                if (runtime.IsCurrentAllSaintsWakeActor(probe, actorClassId))
                {
                    ids.push_back(id);
                    break;
                }
            }
        }
        return ids;
    };
    const auto basketIds = [&](const std::size_t city)
    {
        return overflowActorIds(city, policy.basketClassId);
    };
    const auto basketId = [&](const std::size_t city)
    {
        const auto ids = basketIds(city);
        return ids.empty() ? std::uint32_t{ 0 } : ids.front();
    };

    SECTION("two-player contention, once-only grants and independent shares in every city")
    {
        for (std::size_t city = 0; city < policy.cities.size(); ++city)
        {
            auto       finder    = addPlayer(0xF100 + static_cast<std::uint32_t>(city) * 2, city);
            auto       other     = addPlayer(finder->SessionId() + 1, city, true);
            const auto before    = count(*finder, policy.cookieItemId);
            auto       competing = SeasonalRequest(app, *other, impId(city));
            competing.operation  = AllSaintsWakeOperation::ClaimImp;
            auto answer          = claimImp(*finder, impId(city));
            CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(competing).applied);
            answer.choice   = city == 1 ? 1 : 0;
            const auto paid = runtime.ApplyAllSaintsWakeOperation(answer);
            REQUIRE(paid.applied);
            const auto grant = city == 1 ? 5U : 9U;
            CHECK(paid.quantity == grant);
            CHECK(count(*finder, policy.cookieItemId) == before + grant);
            CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(answer).applied);
            app.TrackRuntimeItemIdsForCleanup(finder->SessionId());
            const auto basket = basketId(city);
            REQUIRE(basket != 0);
            for (auto* player : { finder.get(), other.get() })
            {
                const auto held   = count(*player, policy.cookieItemId);
                auto       search = SeasonalRequest(app, *player, basket);
                search.operation  = AllSaintsWakeOperation::SearchBasket;
                REQUIRE(runtime.ApplyAllSaintsWakeOperation(search).applied);
                CHECK(count(*player, policy.cookieItemId) == held + 3);
                CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(search).applied);
                ++search.actorGeneration;
                CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(search).applied);
                app.TrackRuntimeItemIdsForCleanup(player->SessionId());
            }
        }
    }

    SECTION("the server selects the answer and two shuffled alternatives for all twenty riddles")
    {
        auto player = addPlayer(0xF180, 0);
        // Draw order: riddle group, first alternative (of four), second (of three), then the
        // three-way and two-way shuffle swaps.
        std::vector<std::uint32_t> draws;
        std::vector<std::uint32_t> uppers;
        bool                       claiming = false;
        // Claims record every draw; population respawns after a release take the last home.
        runtime.SetAllSaintsWakeRandom([&](const std::uint32_t upper)
                                       {
                                           if (!claiming)
                                           {
                                               return upper - 1;
                                           }
                                           uppers.push_back(upper);
                                           return uppers.size() <= draws.size() ? draws[uppers.size() - 1] : upper - 1;
                                       });
        // Shuffle swaps that leave the answer at positions 1, 2 and 3.
        const std::array<std::array<std::uint32_t, 2>, 3> placements{ { { 2, 1 }, { 2, 0 }, { 0, 1 } } };
        const auto                                        claim = [&](const std::uint32_t group, const std::uint32_t first, const std::uint32_t second, const std::size_t position)
        {
            draws = { group, first, second, placements[position][0], placements[position][1] };
            uppers.clear();
            auto request      = SeasonalRequest(app, *player, impId(0));
            request.operation = AllSaintsWakeOperation::ClaimImp;
            claiming          = true;
            const auto riddle = runtime.ApplyAllSaintsWakeOperation(request);
            claiming          = false;
            REQUIRE(riddle.applied);
            CHECK(uppers == std::vector<std::uint32_t>{ static_cast<std::uint32_t>(policy.riddles.size()), 4, 3, 3, 2 });
            request.claimId   = riddle.claimId;
            request.operation = AllSaintsWakeOperation::ReleaseImp;
            REQUIRE(runtime.ApplyAllSaintsWakeOperation(request).applied);
            auto* session              = runtime.Sessions().GetSession(player->SessionId());
            session->currentEventOwner = 0;
            session->currentEventName.clear();
            runtime.ReconcileAllSaintsWakePopulation(now);
            request.operation = AllSaintsWakeOperation::AnswerImp;
            CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
            return riddle;
        };
        for (std::uint32_t group = 0; group < policy.riddles.size(); ++group)
        {
            INFO(group);
            const auto& candidates = policy.riddles[group].candidates;
            for (std::size_t position = 0; position < placements.size(); ++position)
            {
                INFO(position);
                const auto riddle = claim(group, group % 4, (group + position) % 3, position);
                CHECK(riddle.question == policy.riddles[group].question);
                CHECK(riddle.expectedChoice == position + 1);
                CHECK(riddle.choices[position] == riddle.question + 1);
                const auto first  = riddle.choices[(position + 1) % 3];
                const auto second = riddle.choices[(position + 2) % 3];
                CHECK(first != second);
                for (const auto alternative : { first, second })
                {
                    CHECK(alternative != riddle.question + 1);
                    CHECK(std::find(candidates.begin(), candidates.end(), alternative) != candidates.end());
                }
            }
        }
        // Every pair of the four alternatives is reachable.
        std::set<std::pair<std::uint32_t, std::uint32_t>> pairs;
        for (std::uint32_t first = 0; first < 4; ++first)
        {
            for (std::uint32_t second = 0; second < 3; ++second)
            {
                const auto riddle = claim(0, first, second, 0);
                pairs.insert(std::minmax(riddle.choices[1], riddle.choices[2]));
            }
        }
        CHECK(pairs.size() == 6);
        // Question 18 stores ANSWER_18_5 first; the answer key stays ANSWER_18_1 (question + 1).
        const auto eighteen = policy.riddles[17];
        REQUIRE(eighteen.candidates[0] == eighteen.question + 5);
        REQUIRE(eighteen.candidates[1] == eighteen.question + 1);
        const auto q = eighteen.question;
        CHECK(claim(17, 0, 0, 0).choices == std::array<std::uint32_t, 3>{ q + 1, q + 5, q + 4 });
        CHECK(claim(17, 0, 0, 1).choices == std::array<std::uint32_t, 3>{ q + 5, q + 1, q + 4 });
        CHECK(claim(17, 0, 0, 2).choices == std::array<std::uint32_t, 3>{ q + 4, q + 5, q + 1 });
        CHECK(claim(17, 2, 2, 1).choices == std::array<std::uint32_t, 3>{ q + 2, q + 1, q + 3 });
        CHECK(count(*player, policy.cookieItemId) == 0);
    }

    SECTION("a replacement basket starts a fresh claimant generation")
    {
        auto finder = addPlayer(0xF190, 0);
        auto sharer = addPlayer(0xF191, 0, true);
        auto answer = claimImp(*finder, impId(0));
        REQUIRE(runtime.ApplyAllSaintsWakeOperation(answer).applied);
        auto search      = SeasonalRequest(app, *sharer, basketId(0));
        search.operation = AllSaintsWakeOperation::SearchBasket;
        REQUIRE(runtime.ApplyAllSaintsWakeOperation(search).applied);
        const auto stale                 = search;
        auto*      finderSession         = runtime.Sessions().GetSession(finder->SessionId());
        auto*      sharerSession         = runtime.Sessions().GetSession(sharer->SessionId());
        finderSession->currentEventOwner = 0;
        sharerSession->currentEventOwner = 0;
        const auto later                 = now + RealMillisCeil(EorzeaClock::Minutes{ 20 });
        // One millisecond before the deadline the basket is still current; at it, a replacement stands in.
        app.SetAllSaintsWakeClock({ later - 1, 10, 18 });
        runtime.ReconcileAllSaintsWakePopulation(later - 1);
        CHECK(runtime.IsCurrentAllSaintsWakeActor(stale, policy.basketClassId));
        app.SetAllSaintsWakeClock({ later, 10, 18 });
        runtime.ReconcileAllSaintsWakePopulation(later);
        answer = claimImp(*finder, impId(0));
        REQUIRE(runtime.ApplyAllSaintsWakeOperation(answer).applied);
        const auto replacement = basketId(0);
        REQUIRE(replacement != 0);
        search = SeasonalRequest(app, *sharer, replacement);
        CHECK(search.actorGeneration != stale.actorGeneration);
        CHECK_FALSE(runtime.IsCurrentAllSaintsWakeActor(stale, policy.basketClassId));
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(stale).applied);
        search.operation = AllSaintsWakeOperation::SearchBasket;
        REQUIRE(runtime.ApplyAllSaintsWakeOperation(search).applied);
        CHECK(count(*sharer, policy.cookieItemId) == 6);
        CHECK(count(*finder, policy.cookieItemId) == 18);
        app.TrackRuntimeItemIdsForCleanup(finder->SessionId());
        app.TrackRuntimeItemIdsForCleanup(sharer->SessionId());
    }

    SECTION("full inventory and definite rollback grant nothing")
    {
        auto                   player  = addPlayer(0xF200, 0);
        auto                   request = claimImp(*player, impId(0));
        auto*                  session = runtime.Sessions().GetSession(player->SessionId());
        auto&                  package = *FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal);
        const auto             saved   = package.items;
        CharacterInventoryItem filler;
        filler.itemId   = 9999999;
        filler.quantity = 1;
        filler.quality  = 1;
        package.items.resize(*GetCharacterItemPackageCapacity(package.packageId), filler);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        CHECK(count(*player, policy.cookieItemId) == 0);
        package.items = saved;
        AllSaintsWakeFault                          fault(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall install(&fault);
        fault.failItem = true;
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        CHECK(count(*player, policy.cookieItemId) == 0);
        CHECK(basketIds(0).empty());
        const auto loaded = LoadCharacterCore(session->character->id);
        REQUIRE(loaded.Succeeded());
        CHECK(SeasonalItemCount(*loaded.character, policy.cookieItemId) == 0);
        REQUIRE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        CHECK(count(*player, policy.cookieItemId) == 9);
        app.TrackRuntimeItemIdsForCleanup(player->SessionId());
    }

    SECTION("a full bag before the imp talk explains the refused reward")
    {
        using bahamut::test::map_lua_runtime::LuaNumberTail;
        auto       player = addPlayer(0xF202, 0);
        const auto imp    = impId(0);
        player->SeedStreamedActor(imp);
        auto* session = runtime.Sessions().GetSession(player->SessionId());
        REQUIRE(session != nullptr);
        auto&      package  = *FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal);
        const auto saved    = package.items;
        const auto contains = [](const auto& result, const std::string_view text)
        {
            return std::any_of(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                               {
                                   return packet.opcode == 0x0130 &&
                                          std::search(packet.payload.begin(), packet.payload.end(), text.begin(), text.end()) != packet.payload.end();
                               });
        };
        // Inventory-full text 60022 travels as an actor game message; its text id sits at payload offset 8.
        const auto fullMessages = [](const auto& result)
        {
            return std::count_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                                 {
                                     return packet.opcode >= 0x0157 && packet.opcode <= 0x015B && packet.payload.size() >= 10 &&
                                            (packet.payload[8] | (packet.payload[9] << 8)) == 60022;
                                 });
        };
        const auto ended = [](const auto& result)
        {
            return std::any_of(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                               {
                                   return packet.opcode == 0x0131;
                               });
        };
        CharacterInventoryItem filler;
        filler.itemId   = 9999999;
        filler.quantity = 1;
        filler.quality  = 1;
        package.items.resize(*GetCharacterItemPackageCapacity(package.packageId), filler);
        const auto bagSize = package.items.size();

        // The bag is full before the real talk claims the imp, so admission cannot filter it out.
        const auto talk = player->StartEvent(imp, "talkDefault", 1);
        REQUIRE(talk.succeeded);
        REQUIRE(contains(talk, "firstUboa"));
        const auto question = player->UpdateEvent(imp, std::nullopt, LuaNumberTail({ 0 }));
        REQUIRE(question.succeeded);
        REQUIRE(contains(question, "firstTalkNomalEvent"));
        const auto ask = player->UpdateEvent(imp, std::nullopt, LuaNumberTail({ 0 }));
        REQUIRE(ask.succeeded);
        REQUIRE(contains(ask, "firstTalkAskEvent"));
        const auto refused = player->UpdateEvent(imp, std::nullopt, LuaNumberTail({ 0 }));
        REQUIRE(refused.succeeded);
        CHECK(contains(refused, "itemFullEvent"));
        CHECK_FALSE(ended(refused));
        const auto closing = player->UpdateEvent(imp, std::nullopt, LuaNumberTail({ 0 }));
        REQUIRE(closing.succeeded);
        CHECK(ended(closing));
        CHECK(fullMessages(refused) + fullMessages(closing) == 1);

        // The atomic refusal still grants no cookies and reserves no basket.
        auto& after = *FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal);
        CHECK(after.items.size() == bagSize);
        CHECK(count(*player, policy.cookieItemId) == 0);
        CHECK(basketIds(0).empty());
        after.items = saved;
    }

    SECTION("lost save reply holds writes and recovers without another grant")
    {
        auto                                        player  = addPlayer(0xF210, 0);
        auto                                        request = claimImp(*player, impId(0));
        AllSaintsWakeFault                          fault(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall install(&fault);
        fault.loseCommit  = true;
        fault.afterCommit = [&]
        {
            fault.failRead = true;
        };
        const auto pending = runtime.ApplyAllSaintsWakeOperation(request);
        CHECK_FALSE(pending.applied);
        CHECK(pending.resultCode == InventorySaveResult::Unknown);
        CHECK(runtime.Sessions().GetSession(player->SessionId())->questOutcomeSaving);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        fault.failRead = false;
        runtime.ReconcileAllSaintsWakePopulation(now);
        CHECK_FALSE(runtime.Sessions().GetSession(player->SessionId())->questOutcomeSaving);
        CHECK(count(*player, policy.cookieItemId) == 9);
        const auto baskets = basketIds(0);
        REQUIRE(baskets.size() == 1);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        runtime.ReconcileAllSaintsWakePopulation(now);
        CHECK(count(*player, policy.cookieItemId) == 9);
        CHECK(basketIds(0) == baskets);
        app.TrackRuntimeItemIdsForCleanup(player->SessionId());
    }

    SECTION("a closed session's uncertain claim cannot hold its replacement")
    {
        auto player  = addPlayer(0xF211, 0);
        auto request = claimImp(*player, impId(0));
        SECTION("imp answer")
        {
        }
        SECTION("basket search")
        {
            REQUIRE(runtime.ApplyAllSaintsWakeOperation(request).applied);
            request           = SeasonalRequest(app, *player, basketId(0));
            request.operation = AllSaintsWakeOperation::SearchBasket;
        }
        const auto                                  before    = *runtime.Sessions().GetSession(player->SessionId())->character;
        const auto                                  paidCount = SeasonalItemCount(before, policy.cookieItemId) +
                                                                (request.operation == AllSaintsWakeOperation::AnswerImp ? policy.correctCookies : policy.basketCookies);
        AllSaintsWakeFault                          fault(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall install(&fault);
        fault.loseCommit  = true;
        fault.afterCommit = [&]
        {
            fault.failRead = true;
        };
        const auto pending = runtime.ApplyAllSaintsWakeOperation(request);
        REQUIRE(pending.resultCode == InventorySaveResult::Unknown);
        REQUIRE(runtime.Sessions().GetSession(player->SessionId())->questOutcomeSaving);
        fault.failRead = false;
        // Registry admission changes the session generation and reloads the saved inventory.
        REQUIRE(runtime.Sessions().ApplySessionBegin({ player->SessionId(), true }, runtime.Zones()).Succeeded());
        auto* session = runtime.Sessions().GetSession(player->SessionId());
        REQUIRE(session->registrationGeneration != request.sessionGeneration);
        const auto replacementGeneration = session->registrationGeneration;
        REQUIRE_FALSE(session->zoneInComplete);
        REQUIRE(session->updatesLocked);
        REQUIRE(count(*player, policy.cookieItemId) == paidCount);
        const auto         after = *session->character;
        InventoryOperation operation;
        operation.kind      = InventoryOperationKind::RemoveItem;
        operation.packageId = kCharacterItemPackageNormal;
        operation.itemId    = policy.cookieItemId;
        operation.quantity  = 1;
        operation.quality   = 1;
        const auto saved    = ApplyInventoryOperations(*session->character, session->character->id, std::span(&operation, 1));
        REQUIRE(saved.Succeeded());
        for (const auto& change : saved.stateChanges)
        {
            REQUIRE(bahamut::test::SaveItemChange(session->character->id, change).Succeeded());
        }
        REQUIRE(count(*player, policy.cookieItemId) == paidCount - 1);
        for (const auto* image : { &before, &after })
        {
            std::vector<InventoryRawBeforeItem> raw;
            bool                                rawBeforePending = false;
            CharacterRepositoryError            error            = CharacterRepositoryError::None;
            CHECK_FALSE(InventoryRawBeforeMatches(image->id, *image, raw, rawBeforePending, {}, error));
            CHECK(error == CharacterRepositoryError::None);
        }
        CHECK_FALSE(session->questOutcomeSaving);
        session->questOutcomeSaving = true;
        runtime.ReconcileAllSaintsWakePopulation(now);
        CHECK(session->questOutcomeSaving);
        CHECK(count(*player, policy.cookieItemId) == paidCount - 1);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        session->questOutcomeSaving = false;
        runtime.ReconcileAllSaintsWakePopulation(now);
        CHECK_FALSE(session->questOutcomeSaving);
        CHECK(count(*player, policy.cookieItemId) == paidCount - 1);
        // Registry admission leaves the replacement waiting for the client's login and zone-in.
        const auto login = BuildLanguageCodePacket(player->SessionId(), 1);
        REQUIRE(login.has_value());
        REQUIRE(bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *login).Succeeded());
        REQUIRE(player->CompleteZoneIn().succeeded);
        REQUIRE(session->registrationGeneration == replacementGeneration);
        REQUIRE(session->zoneInComplete);
        REQUIRE_FALSE(session->updatesLocked);
        REQUIRE_FALSE(session->questOutcomeSaving);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        if (request.operation == AllSaintsWakeOperation::SearchBasket)
        {
            auto retry          = SeasonalRequest(app, *player, request.actorId);
            retry.operation     = AllSaintsWakeOperation::SearchBasket;
            const auto rejected = runtime.ApplyAllSaintsWakeOperation(retry);
            CHECK_FALSE(rejected.applied);
            CHECK(rejected.refusal == "claimed");
            CHECK(count(*player, policy.cookieItemId) == paidCount - 1);
        }
        const auto loaded = LoadCharacterCore(session->character->id);
        REQUIRE(loaded.Succeeded());
        CHECK(SeasonalItemCount(*loaded.character, policy.cookieItemId) == paidCount - 1);
        const auto freshImp    = MakeNpcActorId(policy.cities[0].impZoneId, kAllSaintsWakeActorNumberBase + 2);
        auto       freshAnswer = claimImp(*player, freshImp);
        REQUIRE(runtime.ApplyAllSaintsWakeOperation(freshAnswer).applied);
        CHECK(count(*player, policy.cookieItemId) == paidCount - 1 + policy.correctCookies);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(freshAnswer).applied);
        CHECK(count(*player, policy.cookieItemId) == paidCount - 1 + policy.correctCookies);
        app.TrackRuntimeItemIdsForCleanup(player->SessionId());
    }

    SECTION("a live session closes an uncertain claim after an external inventory change")
    {
        auto player  = addPlayer(0xF212, 0);
        auto request = claimImp(*player, impId(0));
        SECTION("imp answer")
        {
        }
        SECTION("basket search")
        {
            REQUIRE(runtime.ApplyAllSaintsWakeOperation(request).applied);
            request           = SeasonalRequest(app, *player, basketId(0));
            request.operation = AllSaintsWakeOperation::SearchBasket;
        }
        auto*      session       = runtime.Sessions().GetSession(player->SessionId());
        const auto before        = *session->character;
        const auto paidCount     = SeasonalItemCount(before, policy.cookieItemId) +
                                   (request.operation == AllSaintsWakeOperation::AnswerImp ? policy.correctCookies : policy.basketCookies);
        const auto basketsBefore = basketIds(0);
        REQUIRE(basketsBefore.size() == (request.operation == AllSaintsWakeOperation::AnswerImp ? 0 : 1));
        const auto               reservedBasket = MakeNpcActorId(policy.cities[0].impZoneId,
                                                                 kAllSaintsWakeActorNumberBase + policy.cities[0].impSlots + 1);
        bahamut::ipc::SessionEnd end{ player->SessionId() };
        end.worldRegistrationGeneration = session->worldRegistrationGeneration;
        AllSaintsWakeFault                          fault(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall install(&fault);
        fault.loseCommit  = true;
        fault.afterCommit = [&]
        {
            fault.failRead = true;
        };
        const auto pending = runtime.ApplyAllSaintsWakeOperation(request);
        REQUIRE_FALSE(pending.applied);
        REQUIRE(pending.resultCode == InventorySaveResult::Unknown);
        REQUIRE(session->questOutcomeSaving);
        app.TickWorld(now);
        REQUIRE(session->questOutcomeSaving);
        CHECK(basketIds(0) == basketsBefore);
        if (request.operation == AllSaintsWakeOperation::AnswerImp)
        {
            const auto replacements = overflowActorIds(0, policy.cities[0].disguiseClasses.front());
            CHECK(std::find(replacements.begin(), replacements.end(), reservedBasket + 1) != replacements.end());
        }
        CHECK(runtime.ProcessSessionEnd(end).error == MapRuntimeError::CharacterSaveFailed);
        CHECK(runtime.ProcessSessionBegin({ player->SessionId(), true }).error == MapRuntimeError::CharacterSaveFailed);
        REQUIRE(session->registrationGeneration == request.sessionGeneration);

        fault.failRead = false;
        auto loaded    = LoadCharacterCore(before.id);
        REQUIRE(loaded.Succeeded());
        const auto after = *loaded.character;
        REQUIRE(SeasonalItemCount(after, policy.cookieItemId) == paidCount);
        InventoryOperation operation;
        operation.kind      = InventoryOperationKind::RemoveItem;
        operation.packageId = kCharacterItemPackageNormal;
        operation.itemId    = policy.cookieItemId;
        operation.quantity  = 1;
        operation.quality   = 1;
        // Another writer updates saved inventory while the claiming session is still held.
        const auto saved = ApplyInventoryOperations(*loaded.character, before.id, std::span(&operation, 1));
        REQUIRE(saved.Succeeded());
        for (const auto& change : saved.stateChanges)
        {
            REQUIRE(bahamut::test::SaveItemChange(before.id, change).Succeeded());
        }
        for (const auto* image : { &before, &after })
        {
            std::vector<InventoryRawBeforeItem> raw;
            bool                                rawBeforePending = false;
            CharacterRepositoryError            error            = CharacterRepositoryError::None;
            REQUIRE_FALSE(InventoryRawBeforeMatches(before.id, *image, raw, rawBeforePending, {}, error));
            REQUIRE(error == CharacterRepositoryError::None);
        }
        app.TickWorld(now);
        REQUIRE_FALSE(session->questOutcomeSaving);
        CHECK(basketIds(0) == basketsBefore);
        CHECK(session->registrationGeneration == request.sessionGeneration);
        REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
        runtime.TickInventoryReload();
        CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
        CHECK(count(*player, policy.cookieItemId) == paidCount - 1);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        app.TickWorld(now);
        CHECK_FALSE(session->questOutcomeSaving);
        CHECK(basketIds(0) == basketsBefore);
        if (request.operation == AllSaintsWakeOperation::SearchBasket)
        {
            auto retry          = SeasonalRequest(app, *player, request.actorId);
            retry.operation     = AllSaintsWakeOperation::SearchBasket;
            const auto rejected = runtime.ApplyAllSaintsWakeOperation(retry);
            CHECK_FALSE(rejected.applied);
            CHECK(rejected.refusal == "claimed");
        }
        loaded = LoadCharacterCore(before.id);
        REQUIRE(loaded.Succeeded());
        CHECK(SeasonalItemCount(*loaded.character, policy.cookieItemId) == paidCount - 1);

        if (request.operation == AllSaintsWakeOperation::AnswerImp)
        {
            auto nextFinder = addPlayer(0xF213, 0);
            // The event-owner wait keeps the despawned imp alive through this tick.
            REQUIRE(runtime.IsCurrentAllSaintsWakeActor(request));
            const auto freshImp    = MakeNpcActorId(policy.cities[0].impZoneId, kAllSaintsWakeActorNumberBase + 2);
            auto       freshAnswer = claimImp(*nextFinder, freshImp);
            REQUIRE(runtime.ApplyAllSaintsWakeOperation(freshAnswer).applied);
            // The closed reservation is reusable while the old imp's event is still finalizing.
            const std::vector<std::uint32_t> expectedBaskets{ reservedBasket };
            CHECK(basketIds(0) == expectedBaskets);
            CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(freshAnswer).applied);
            app.TickWorld(now);
            CHECK(basketIds(0) == expectedBaskets);
            CHECK(count(*nextFinder, policy.cookieItemId) == policy.correctCookies);
            const auto freshLoaded = LoadCharacterCore(runtime.Sessions().GetSession(nextFinder->SessionId())->character->id);
            REQUIRE(freshLoaded.Succeeded());
            CHECK(SeasonalItemCount(*freshLoaded.character, policy.cookieItemId) == policy.correctCookies);
            app.TrackRuntimeItemIdsForCleanup(nextFinder->SessionId());
        }
        const auto basketsAfterDespawn = basketIds(0);

        REQUIRE(runtime.ProcessSessionEnd(end).Succeeded());
        REQUIRE(runtime.Sessions().GetSession(player->SessionId()) == nullptr);
        REQUIRE(runtime.ProcessSessionBegin({ player->SessionId(), true }).Succeeded());
        session = runtime.Sessions().GetSession(player->SessionId());
        REQUIRE(session);
        REQUIRE(session->registrationGeneration != request.sessionGeneration);
        const auto login = BuildLanguageCodePacket(player->SessionId(), 1);
        REQUIRE(login.has_value());
        REQUIRE(bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *login).Succeeded());
        REQUIRE(player->CompleteZoneIn().succeeded);
        REQUIRE_FALSE(session->questOutcomeSaving);
        REQUIRE(session->zoneInComplete);
        REQUIRE_FALSE(session->updatesLocked);
        CHECK(count(*player, policy.cookieItemId) == paidCount - 1);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        app.TickWorld(now);
        CHECK(basketIds(0) == basketsAfterDespawn);
        if (request.operation == AllSaintsWakeOperation::SearchBasket)
        {
            auto retry          = SeasonalRequest(app, *player, request.actorId);
            retry.operation     = AllSaintsWakeOperation::SearchBasket;
            const auto rejected = runtime.ApplyAllSaintsWakeOperation(retry);
            CHECK_FALSE(rejected.applied);
            CHECK(rejected.refusal == "claimed");
        }
        CHECK_FALSE(session->questOutcomeSaving);
        CHECK(count(*player, policy.cookieItemId) == paidCount - 1);
        loaded = LoadCharacterCore(before.id);
        REQUIRE(loaded.Succeeded());
        CHECK(SeasonalItemCount(*loaded.character, policy.cookieItemId) == paidCount - 1);
        app.TrackRuntimeItemIdsForCleanup(player->SessionId());
    }

    SECTION("a live first exchange closes a neither-image claim and resyncs its journal and inventory")
    {
        auto        player    = addPlayer(0xF214, 0);
        const auto& prize     = policy.prizes.front();
        const auto  paidCount = prize.cookieCost + 1;
        REQUIRE(player->SendChat("!additem " + std::to_string(policy.cookieItemId) + " " + std::to_string(prize.cookieCost + paidCount) + " 1").succeeded);
        auto* session                                      = runtime.Sessions().GetSession(player->SessionId());
        session->zoneId                                    = policy.cities[0].runnerZoneId;
        const auto runner                                  = MakeNpcActorId(session->zoneId, kAllSaintsWakeActorNumberBase);
        auto       request                                 = SeasonalRequest(app, *player, runner);
        request.operation                                  = AllSaintsWakeOperation::ExchangePrize;
        request.choice                                     = prize.menuReturn;
        const auto                                  before = *session->character;
        AllSaintsWakeFault                          fault(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall install(&fault);
        fault.loseCommit  = true;
        fault.afterCommit = [&]
        {
            fault.failRead = true;
        };
        const auto pending = runtime.ApplyAllSaintsWakeOperation(request);
        REQUIRE_FALSE(pending.applied);
        REQUIRE(pending.resultCode == InventorySaveResult::Unknown);
        REQUIRE(session->questOutcomeSaving);
        app.TickWorld(now);
        REQUIRE(session->questOutcomeSaving);
        REQUIRE(player->HasQuest(policy.questId));
        CHECK(count(*player, prize.itemId) == 0);

        fault.failRead = false;
        auto loaded    = LoadCharacterCore(before.id);
        REQUIRE(loaded.Succeeded());
        const auto after = *loaded.character;
        REQUIRE(SeasonalItemCount(after, policy.cookieItemId) == paidCount);
        REQUIRE(SeasonalItemCount(after, prize.itemId) == 1);
        InventoryOperation operation;
        operation.kind      = InventoryOperationKind::RemoveItem;
        operation.packageId = kCharacterItemPackageNormal;
        operation.itemId    = policy.cookieItemId;
        operation.quantity  = 1;
        operation.quality   = 1;
        const auto saved    = ApplyInventoryOperations(*loaded.character, before.id, std::span(&operation, 1));
        REQUIRE(saved.Succeeded());
        for (const auto& change : saved.stateChanges)
        {
            REQUIRE(bahamut::test::SaveItemChange(before.id, change).Succeeded());
        }
        for (const auto* image : { &before, &after })
        {
            std::vector<InventoryRawBeforeItem> raw;
            bool                                rawBeforePending = false;
            CharacterRepositoryError            error            = CharacterRepositoryError::None;
            REQUIRE_FALSE(InventoryRawBeforeMatches(before.id, *image, raw, rawBeforePending, {}, error));
            REQUIRE(error == CharacterRepositoryError::None);
        }

        app.TickWorld(now);
        REQUIRE_FALSE(session->questOutcomeSaving);
        REQUIRE(session->registrationGeneration == request.sessionGeneration);
        REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
        REQUIRE(session->questOutcomeReload.has_value());
        CHECK(session->questOutcomeReload->questId == policy.questId);
        CHECK_FALSE(session->questOutcomeReload->acceptance);
        runtime.TickInventoryReload();
        CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
        CHECK(count(*player, policy.cookieItemId) == paidCount - 1);
        CHECK(count(*player, prize.itemId) == 1);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);

        // The next inventory action resolves the held quest outcome before it writes.
        const auto gil = count(*player, 1000001U);
        REQUIRE(player->SendChat("!addcurrency 1000001 1").succeeded);
        CHECK(count(*player, 1000001U) == gil + 1);
        CHECK_FALSE(session->questOutcomeReload.has_value());
        CHECK_FALSE(player->HasQuest(policy.questId));
        CHECK_FALSE(session->activeQuests.contains(policy.questId));
        CHECK(std::count(session->character->completedQuests.begin(), session->character->completedQuests.end(), policy.questId) == 1);
        auto retry      = SeasonalRequest(app, *player, runner);
        retry.operation = AllSaintsWakeOperation::ExchangePrize;
        retry.choice    = prize.menuReturn;
        REQUIRE(retry.interactionGeneration != request.interactionGeneration);
        const auto rejected = runtime.ApplyAllSaintsWakeOperation(retry);
        CHECK_FALSE(rejected.applied);
        CHECK(rejected.refusal == "duplicateRewardItem");
        app.TickWorld(now);
        runtime.TickInventoryReload();
        CHECK(count(*player, policy.cookieItemId) == paidCount - 1);
        CHECK(count(*player, prize.itemId) == 1);
        loaded = LoadCharacterCore(before.id);
        REQUIRE(loaded.Succeeded());
        CHECK(SeasonalItemCount(*loaded.character, policy.cookieItemId) == paidCount - 1);
        CHECK(SeasonalItemCount(*loaded.character, prize.itemId) == 1);
        CHECK_FALSE(std::any_of(loaded.character->scenarioQuests.begin(), loaded.character->scenarioQuests.end(), [&](const auto& quest)
                                {
                                    return (quest.questId & kCharacterScenarioQuestIdMask) == policy.questId;
                                }));
        CHECK(std::count(loaded.character->completedQuests.begin(), loaded.character->completedQuests.end(), policy.questId) == 1);
        app.TrackRuntimeItemIdsForCleanup(player->SessionId());
    }

    SECTION("basket publication retries the paid reservation while its owner is saving")
    {
        auto       player        = addPlayer(0xF220, 0);
        auto       request       = claimImp(*player, impId(0));
        auto&      definition    = const_cast<AllSaintsWakeDefinition&>(policy);
        const auto basketClass   = definition.basketClassId;
        definition.basketClassId = 0;
        REQUIRE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        CHECK(count(*player, policy.cookieItemId) == 9);
        CHECK(basketId(0) == 0);
        definition.basketClassId    = basketClass;
        auto* session               = runtime.Sessions().GetSession(player->SessionId());
        session->questOutcomeSaving = true;
        runtime.ReconcileAllSaintsWakePopulation(now);
        CHECK(basketId(0) != 0);
        CHECK(session->questOutcomeSaving);
        session->questOutcomeSaving = false;
        CHECK(count(*player, policy.cookieItemId) == 9);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        app.TrackRuntimeItemIdsForCleanup(player->SessionId());
    }

    SECTION("aborts, lease expiry, dawn and off invalidate waiting answers")
    {
        auto player    = addPlayer(0xF230, 0);
        auto request   = claimImp(*player, impId(0));
        request.choice = -3;
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        request.choice = 0;
        SECTION("lease")
        {
            app.SetAllSaintsWakeClock({ now + policy.impLeaseMillis, 10, 18 });
        }
        SECTION("dawn")
        {
            app.SetAllSaintsWakeClock({ RealMillisCeil(EorzeaClock::Hours{ 24 + 5 }), 10, 18 });
            runtime.ReconcileAllSaintsWake();
        }
        SECTION("off")
        {
            Mode(AllSaintsWakeMode::Off);
            runtime.ReconcileAllSaintsWake();
        }
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        CHECK(count(*player, policy.cookieItemId) == 0);
    }

    SECTION("a basket expires after twenty ET minutes and never replays after restart")
    {
        auto player  = addPlayer(0xF240, 0);
        auto request = claimImp(*player, impId(0));
        REQUIRE(runtime.ApplyAllSaintsWakeOperation(request).applied);
        const auto basket = basketId(0);
        REQUIRE(basket != 0);
        auto search        = SeasonalRequest(app, *player, basket);
        search.operation   = AllSaintsWakeOperation::SearchBasket;
        const auto expires = now + RealMillisCeil(EorzeaClock::Minutes{ 20 });
        // One millisecond before the deadline another player can still search; at it, nobody can.
        auto sharer = addPlayer(0xF241, 0, true);
        app.SetAllSaintsWakeClock({ expires - 1, 10, 18 });
        auto lastMoment      = SeasonalRequest(app, *sharer, basket);
        lastMoment.operation = AllSaintsWakeOperation::SearchBasket;
        CHECK(runtime.ApplyAllSaintsWakeOperation(lastMoment).applied);
        app.SetAllSaintsWakeClock({ expires, 10, 18 });
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(search).applied);
        CHECK(count(*player, policy.cookieItemId) == 9);
        runtime.StopAllSaintsWake();
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(search).applied);
        app.TrackRuntimeItemIdsForCleanup(player->SessionId());
        app.TrackRuntimeItemIdsForCleanup(sharer->SessionId());
        app.Reset();
        CHECK(app.ActorSpawnCount() <= baseline + 12);
    }

    SECTION("native whitelist and atomic first and completed exchanges")
    {
        auto player = addPlayer(0xF250, 0);
        for (const auto quantity : { 99, 99, 2 })
        {
            REQUIRE(player->SendChat("!additem " + std::to_string(policy.cookieItemId) + " " + std::to_string(quantity) + " 1").succeeded);
        }
        REQUIRE(count(*player, policy.cookieItemId) == 200);
        auto* session     = runtime.Sessions().GetSession(player->SessionId());
        session->zoneId   = policy.cities[0].runnerZoneId;
        const auto runner = MakeNpcActorId(session->zoneId, kAllSaintsWakeActorNumberBase);
        for (const auto choice : { 3, -3, 8, 10, 15 })
        {
            auto exchange      = SeasonalRequest(app, *player, runner);
            exchange.operation = AllSaintsWakeOperation::ExchangePrize;
            exchange.choice    = choice;
            CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(exchange).applied);
            CHECK(player->HasQuest(policy.questId));
            CHECK(count(*player, policy.cookieItemId) == 200);
        }
        auto exchange      = SeasonalRequest(app, *player, runner);
        exchange.operation = AllSaintsWakeOperation::ExchangePrize;
        exchange.choice    = 11;
        {
            AllSaintsWakeFault                          fault(bahamut::db::GetDatabase());
            bahamut::db::testing::ScopedDatabaseInstall install(&fault);
            fault.failItem = true;
            CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(exchange).applied);
            CHECK(count(*player, policy.cookieItemId) == 200);
            CHECK(count(*player, 8013301) == 0);
            CHECK(player->HasQuest(policy.questId));
            const auto loaded = LoadCharacterCore(session->character->id);
            REQUIRE(loaded.Succeeded());
            CHECK(SeasonalItemCount(*loaded.character, policy.cookieItemId) == 200);
            CHECK(loaded.character->completedQuests.empty());
        }
        for (const auto& prize : policy.prizes)
        {
            exchange           = SeasonalRequest(app, *player, runner);
            exchange.operation = AllSaintsWakeOperation::ExchangePrize;
            exchange.choice    = prize.menuReturn;
            const auto held    = count(*player, policy.cookieItemId);
            REQUIRE(runtime.ApplyAllSaintsWakeOperation(exchange).applied);
            CHECK(count(*player, policy.cookieItemId) == held - prize.cookieCost);
            CHECK(count(*player, prize.itemId) == 1);
            CHECK_FALSE(player->HasQuest(policy.questId));
            CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(exchange).applied);
            app.TrackRuntimeItemIdsForCleanup(player->SessionId());
            exchange           = SeasonalRequest(app, *player, runner);
            exchange.operation = AllSaintsWakeOperation::ExchangePrize;
            exchange.choice    = prize.menuReturn;
            CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(exchange).applied);
            CHECK(count(*player, policy.cookieItemId) == held - prize.cookieCost);
        }
        const auto loaded = LoadCharacterCore(session->character->id);
        REQUIRE(loaded.Succeeded());
        CHECK_FALSE(std::any_of(loaded.character->scenarioQuests.begin(), loaded.character->scenarioQuests.end(), [&](const auto& quest)
                                {
                                    return (quest.questId & kCharacterScenarioQuestIdMask) == policy.questId;
                                }));
        CHECK(std::count(loaded.character->completedQuests.begin(), loaded.character->completedQuests.end(), policy.questId) == 1);
        CHECK(SeasonalItemCount(*loaded.character, policy.cookieItemId) == 38);
    }

    SECTION("an uncertain first trade recovers debit, prize and completion together")
    {
        auto player = addPlayer(0xF260, 0);
        REQUIRE(player->SendChat("!additem 3010417 3 1").succeeded);
        auto*      session  = runtime.Sessions().GetSession(player->SessionId());
        const auto runner   = MakeNpcActorId(session->zoneId, kAllSaintsWakeActorNumberBase);
        auto       exchange = SeasonalRequest(app, *player, runner);
        exchange.operation  = AllSaintsWakeOperation::ExchangePrize;
        exchange.choice     = 11;
        AllSaintsWakeFault                          fault(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall install(&fault);
        fault.loseCommit  = true;
        fault.afterCommit = [&]
        {
            fault.failRead = true;
        };
        const auto pending = runtime.ApplyAllSaintsWakeOperation(exchange);
        CHECK_FALSE(pending.applied);
        CHECK(pending.resultCode == InventorySaveResult::Unknown);
        CHECK(player->HasQuest(policy.questId));
        CHECK(count(*player, policy.cookieItemId) == 3);
        CHECK(count(*player, 8013301) == 0);
        {
            const auto savedCharacter = LoadCharacterCore(session->character->id);
            REQUIRE(savedCharacter.Succeeded());
            CHECK(SeasonalItemCount(*savedCharacter.character, policy.cookieItemId) == 0);
            CHECK(SeasonalItemCount(*savedCharacter.character, 8013301) == 1);
            CHECK_FALSE(std::any_of(savedCharacter.character->scenarioQuests.begin(), savedCharacter.character->scenarioQuests.end(), [&](const auto& quest)
                                    {
                                        return (quest.questId & kCharacterScenarioQuestIdMask) == policy.questId;
                                    }));
            CHECK(std::count(savedCharacter.character->completedQuests.begin(), savedCharacter.character->completedQuests.end(), policy.questId) == 1);
        }
        fault.failRead = false;
        runtime.ReconcileAllSaintsWakePopulation(now);
        CHECK_FALSE(player->HasQuest(policy.questId));
        CHECK(count(*player, policy.cookieItemId) == 0);
        CHECK(count(*player, 8013301) == 1);
        CHECK_FALSE(runtime.ApplyAllSaintsWakeOperation(exchange).applied);
        const auto loaded = LoadCharacterCore(session->character->id);
        REQUIRE(loaded.Succeeded());
        CHECK(SeasonalItemCount(*loaded.character, policy.cookieItemId) == 0);
        CHECK(SeasonalItemCount(*loaded.character, 8013301) == 1);
        CHECK_FALSE(std::any_of(loaded.character->scenarioQuests.begin(), loaded.character->scenarioQuests.end(), [&](const auto& quest)
                                {
                                    return (quest.questId & kCharacterScenarioQuestIdMask) == policy.questId;
                                }));
        CHECK(std::count(loaded.character->completedQuests.begin(), loaded.character->completedQuests.end(), policy.questId) == 1);
        app.TrackRuntimeItemIdsForCleanup(player->SessionId());
    }
}
