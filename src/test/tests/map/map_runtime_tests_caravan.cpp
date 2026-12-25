#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "harness/test_application.h"
#include "harness/test_player.h"

#include "actor/achievement_data.h"
#include "actor/script/script_actors.h"
#include "db/database.h"
#include "hash/murmur2.h"
#include "ipc_structs.h"
#include "map/map_runtime_social.h"
#include "map_runtime.h"
#include "protocol/opcodes.h"
#include "session_lifecycle.h"
#include "zone/zone_in_dispatch.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{

class CaravanGuideCatalog
{
public:
    explicit CaravanGuideCatalog(bool enabled)
    {
        if (!enabled)
        {
            return;
        }
        static_cast<void>(bahamut::test::ProductionMapStaticData());
        classInserted_ = bahamut::db::PreparedStmt(
                             "INSERT INTO actor_class (id, class_path, property_flags, event_conditions) "
                             "VALUES (?, '/Chara/Npc/Populace/PopulaceCaravanGuide', 1, ?)",
                             kId,
                             std::string(R"({"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}]})")) != nullptr;
        if (classInserted_)
        {
            graphicInserted_ = bahamut::db::PreparedStmt("INSERT INTO actor_class_graphic (id) VALUES (?)", kId) != nullptr;
        }
        if (graphicInserted_)
        {
            const auto spawn = bahamut::db::PreparedStmt(
                "INSERT INTO actor_spawn_locations (id, actor_class_id, unique_id, zone_id, position_x, position_y, position_z, rotation) "
                "SELECT ?, ?, 'Test_Caravan_Guide', zone_id, position_x, position_y, position_z, rotation "
                "FROM actor_spawn_locations WHERE zone_id = 130 AND unique_id = 'Storm_Friont' AND private_area_name = ''",
                kId,
                kId);
            spawnInserted_ = spawn != nullptr && spawn->RowsAffected() == 1;
        }
    }

    CaravanGuideCatalog(const CaravanGuideCatalog&)            = delete;
    CaravanGuideCatalog& operator=(const CaravanGuideCatalog&) = delete;

    ~CaravanGuideCatalog()
    {
        if (spawnInserted_)
        {
            static_cast<void>(bahamut::db::PreparedStmt("DELETE FROM actor_spawn_locations WHERE id = ?", kId));
        }
        if (graphicInserted_)
        {
            static_cast<void>(bahamut::db::PreparedStmt("DELETE FROM actor_class_graphic WHERE id = ?", kId));
        }
        if (classInserted_)
        {
            static_cast<void>(bahamut::db::PreparedStmt("DELETE FROM actor_class WHERE id = ?", kId));
        }
    }

private:
    // High fixture ids keep the temporary catalog rows clear of production rows.
    static constexpr std::uint32_t kId              = 4230000000U;
    bool                           classInserted_   = false;
    bool                           graphicInserted_ = false;
    bool                           spawnInserted_   = false;
};

class CaravanRun
{
    CaravanGuideCatalog guideCatalog_;

public:
    explicit CaravanRun(bool bindGuide = true)
    : guideCatalog_(bindGuide)
    , app(bahamut::test::ProductionMapStaticData())
    , player(app, 0x100)
    {
        bahamut::test::PlayerSpec spec;
        spec.zoneId         = 130;
        spec.position       = { 1121.300, 45.470, -913.200, 1.100 };
        spec.mainSkill      = 2;
        spec.mainSkillLevel = 25;
        spec.gmLevel        = 3;
        auto character      = bahamut::test::MakeTestCharacter(spec);
        character.gcCurrent = 1;
        app.RegisterCharacter(std::move(character));
        REQUIRE(player.Login().succeeded);
        REQUIRE(player.CompleteZoneIn().succeeded);
        app.Runtime().EnableAchievementLookup();
        manager = bahamut::test::ProductionScriptActorId(130, "Storm_Friont");
        REQUIRE(manager != 0);
        if (bindGuide)
        {
            guide = bahamut::test::ProductionScriptActorId(130, "Test_Caravan_Guide");
            REQUIRE(guide != 0);
        }
    }

    bahamut::map::MapSession& Session()
    {
        auto* session = app.Runtime().Sessions().GetSession(0x100);
        REQUIRE(session != nullptr);
        return *session;
    }

    bahamut::map::MapContentAreaState& Area()
    {
        auto&      areas = Session().contentAreas;
        const auto found = std::find_if(areas.begin(), areas.end(), [](const auto& area)
                                        {
                                            return area.contentScript == "CaravanGuard/CaravanGuardDirector" && !area.isFinished;
                                        });
        REQUIRE(found != areas.end());
        return *found;
    }

    bool Running()
    {
        return std::any_of(Session().contentAreas.begin(), Session().contentAreas.end(), [](const auto& area)
                           {
                               return area.contentScript == "CaravanGuard/CaravanGuardDirector" && !area.isFinished;
                           });
    }

    bahamut::test::EventCallResult Start(bool arrive = true)
    {
        const auto talk = player.StartEvent(manager, "talkDefault", 1);
        INFO(talk.errorName);
        REQUIRE(talk.succeeded);
        const auto accepted = player.UpdateEvent(0, std::nullopt, { 0, 0, 0, 0, 1 });
        INFO(accepted.errorName);
        REQUIRE(accepted.succeeded);
        REQUIRE(Running());
        if (arrive)
        {
            REQUIRE(player.CompleteZoneIn().succeeded);
        }
        Tick(0);
        return accepted;
    }

    void Tick(std::uint64_t delta)
    {
        now += delta;
        app.Runtime().TickContentUpdate(now);
    }

    std::uint32_t Escort()
    {
        for (const auto& actor : Area().spawnedActors)
        {
            if (actor.isBattleNpc && !actor.isHostile)
            {
                return actor.actorId;
            }
        }
        FAIL("caravan has no escort");
        return 0;
    }

    void ClearWave()
    {
        std::vector<std::uint32_t> attackers;
        for (const auto& actor : Area().spawnedActors)
        {
            if (actor.isHostile && !actor.isDefeated)
            {
                attackers.push_back(actor.actorId);
            }
        }
        REQUIRE(attackers.size() == 2);
        for (const auto id : attackers)
        {
            REQUIRE(app.Runtime().DamageMob(id, 0x100, 100000).Succeeded());
        }
        Tick(0);
    }

    std::uint32_t Experience()
    {
        return Session().character->classExperience.GetExperienceForClassId(bahamut::ClassId::Pug).value_or(0);
    }

    std::uint32_t Cargo(std::uint32_t achievementId = 1558, std::uint32_t actorId = 0x100)
    {
        const auto progress = bahamut::map::GetAchievementProgress(actorId, achievementId);
        REQUIRE(progress.Succeeded());
        return progress.progress->progress;
    }

    void Succeed()
    {
        Tick(8000);
        ClearWave();
        Tick(8000);
        ClearWave();
        Tick(8000);
        REQUIRE_FALSE(Running());
    }

    void Claim(bahamut::test::TestPlayer& claimant)
    {
        REQUIRE(guide != 0);
        REQUIRE(claimant.StartEvent(guide, "talkDefault", 1).succeeded);
        REQUIRE(claimant.UpdateEvent().succeeded);
    }

    bahamut::test::TestApplication app;
    bahamut::test::TestPlayer      player;
    std::uint32_t                  manager = 0;
    std::uint32_t                  guide   = 0;
    std::uint64_t                  now     = 1000;
};

using SentPacket = decltype(bahamut::test::EventCallResult::clientSends)::value_type;

// The caravan step values in send order, read back from exact work/step packets.
std::vector<std::uint8_t> SentSteps(const std::vector<SentPacket>& packets, const std::uint32_t directorId, const std::uint32_t finishTime)
{
    using namespace bahamut::protocol::map;
    constexpr std::array<std::uint8_t, 4> kSteps{ 40, 70, 80, 90 };
    std::vector<std::uint8_t>             steps;
    for (const auto& packet : packets)
    {
        for (const std::uint8_t step : kSteps)
        {
            const std::vector<SetActorPropertyValue> values{
                MakeSetActorPropertyUInt32(bahamut::hash::MurmurHash2("work.finishTime"), finishTime),
                MakeSetActorPropertyByte(bahamut::hash::MurmurHash2("work.step"), step)
            };
            const auto expected = BuildSetActorPropertyValuesPacket(directorId, "work/step", values);
            REQUIRE(expected);
            if (packet.sourceId == directorId &&
                std::equal(expected->payload.begin(), expected->payload.end(), packet.payload.begin(), packet.payload.end()))
            {
                steps.push_back(step);
            }
        }
    }
    return steps;
}

using Steps = std::vector<std::uint8_t>;

} // namespace

TEST_CASE("Caravan steps open, resolve and never repeat", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    const auto director = run.Area().directorActorId;
    const auto finish   = run.Area().caravanFinishTime;
    const auto drain    = [&run, director, finish]
    {
        return SentSteps(run.player.DrainPendingSessionSends().clientSends, director, finish);
    };
    CHECK(drain() == Steps{ 40, 70 });
    run.Tick(1000);
    CHECK(drain().empty());
    SECTION("success")
    {
        run.Tick(7000);
        run.ClearWave();
        run.Tick(8000);
        run.ClearWave();
        CHECK(drain().empty());
        run.Tick(8000);
        const auto sent = run.player.DrainPendingSessionSends().clientSends;
        CHECK(SentSteps(sent, director, finish) == Steps{ 80 });
        // The step must reach the client while it still holds the Director.
        const auto removed = std::find_if(sent.begin(), sent.end(), [director](const auto& packet)
                                          {
                                              return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RemoveActor) && packet.sourceId == director;
                                          });
        REQUIRE(removed != sent.end());
        CHECK(SentSteps({ sent.begin(), removed }, director, finish) == Steps{ 80 });
    }
    SECTION("destroyed escort")
    {
        run.app.Runtime().Mobs().GetOrCreate(run.Escort()).SetHp(0);
        run.Tick(1000);
        CHECK(drain() == Steps{ 90 });
    }
    SECTION("timeout")
    {
        run.Tick(300000);
        CHECK(drain() == Steps{ 90 });
    }
    SECTION("owner KO")
    {
        run.player.SetHp(0);
        run.Tick(1000);
        CHECK(drain() == Steps{ 90 });
    }
    SECTION("manager abandon")
    {
        const auto& actors  = run.Area().spawnedActors;
        const auto  manager = std::find_if(actors.begin(), actors.end(), [](const auto& actor)
                                           {
                                              return actor.uniqueId == "Caravan_Manager";
                                           });
        REQUIRE(manager != actors.end());
        REQUIRE(run.player.StartEvent(manager->actorId, "talkDefault", 1).succeeded);
        const auto abandoned = run.player.UpdateEvent(0, std::nullopt, { 0, 0, 0, 0, 1 });
        REQUIRE(abandoned.succeeded);
        CHECK(SentSteps(abandoned.clientSends, director, finish).empty());
        CHECK(drain().empty());
    }
    CHECK_FALSE(run.Running());
}

TEST_CASE("Caravan director spawn carries the client class and route arguments", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    const auto started = run.Start(false);
    const auto arrived = run.player.CompleteZoneIn();
    REQUIRE(arrived.succeeded);
    std::vector<std::uint8_t> expected{ 0x02 };
    const std::string         classPath = "/Director/CaravanGuard/CaravanGuardDirector";
    expected.insert(expected.end(), classPath.begin(), classPath.end());
    expected.insert(expected.end(), { 0x00, 0x04, 0x04, 0x04, 0x04, 0x04 });
    for (const std::uint32_t value : { 1U, 1031U, 1030U, 3210501U, 3210502U, 3210503U })
    {
        expected.insert(expected.end(),
                        { 0x00, static_cast<std::uint8_t>(value >> 24), static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value) });
    }
    expected.push_back(0x0F);
    bool found = false;
    for (const auto* packets : { &started.clientSends, &started.zoneInClientSends, &arrived.clientSends, &arrived.zoneInClientSends })
    {
        for (const auto& packet : *packets)
        {
            if (packet.opcode != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::ActorInstantiate) ||
                packet.sourceId != run.Area().directorActorId)
            {
                continue;
            }
            found                       = true;
            const std::string className = "CaravanGuardDirector";
            REQUIRE(packet.payload.size() >= 0x44 + expected.size());
            CHECK(std::equal(className.begin(), className.end(), packet.payload.begin() + 0x24));
            CHECK(packet.payload[0x24 + className.size()] == 0);
            CHECK(std::equal(expected.begin(), expected.end(), packet.payload.begin() + 0x44));
        }
    }
    CHECK(found);
}

TEST_CASE("Caravan manager starts and advances an owned escort", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    const auto escort = run.Escort();
    REQUIRE(run.app.Runtime().Mobs().Get(escort) != nullptr);
    const auto start = run.app.Runtime().Mobs().Get(escort)->position;
    run.Tick(4000);
    CHECK(run.Area().caravanProgress == 16);
    CHECK(run.app.Runtime().Mobs().Get(escort)->position.x > start.x);
    CHECK(run.Area().spawnedActors.size() == 2);
}

TEST_CASE("Caravan guide claims cargo once after success", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    const auto escort = run.Escort();
    run.Tick(8000);
    run.ClearWave();
    run.Tick(8000);
    run.ClearWave();
    const auto before = run.Experience();
    run.Tick(8000);
    CHECK_FALSE(run.Running());
    CHECK(run.Experience() == before);
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->cargo == 9);
    CHECK(run.Cargo() == 0);
    CHECK(run.app.Runtime().Mobs().Get(escort) == nullptr);
    run.Tick(1000);
    CHECK(run.Experience() == before);
    CHECK(run.player.CurrentPrivateAreaName().empty());
    REQUIRE(run.player.CompleteZoneIn().succeeded);
    run.Claim(run.player);
    CHECK_FALSE(run.Session().pendingCaravanResult);
    for (std::uint32_t id = 1558; id <= 1562; ++id)
    {
        CHECK(run.Cargo(id) == 9);
    }
    CHECK(run.Experience() == before);
    run.Claim(run.player);
    CHECK(run.Cargo() == 9);
}

TEST_CASE("Production caravans leave cargo pending without a guide", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run(false);
    const auto actors = bahamut::map::QueryScriptActors{}.GetActorSpawnDefinitions(bahamut::test::ProductionZoneRegistry());
    REQUIRE(actors.Succeeded());
    CHECK(std::none_of(actors.definitions.begin(), actors.definitions.end(), [](const auto& actor)
                       {
                           return actor.classPath.ends_with("/PopulaceCaravanGuide");
                       }));
    run.Start();
    run.Succeed();
    REQUIRE(run.player.CompleteZoneIn().succeeded);
    run.Tick(1000);
    CHECK_FALSE(run.Running());
    CHECK(run.player.CurrentPrivateAreaName().empty());
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->cargo == 9);
    CHECK_FALSE(run.Session().pendingCaravanResult->achievementTargets);
    for (std::uint32_t id = 1558; id <= 1562; ++id)
    {
        CHECK(run.Cargo(id) == 0);
    }
    run.Start();
    run.Succeed();
    REQUIRE(run.player.CompleteZoneIn().succeeded);
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->cargo == 18);
    CHECK_FALSE(run.Session().pendingCaravanResult->achievementTargets);
}

TEST_CASE("Caravan cargo claims complete achievement tiers", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun                                                   run;
    const auto                                                   tier = GENERATE(std::uint32_t{ 0 }, std::uint32_t{ 1 }, std::uint32_t{ 2 }, std::uint32_t{ 3 }, std::uint32_t{ 4 });
    constexpr std::array<std::uint32_t, 5>                       thresholds{ 100, 500, 1000, 5000, 10000 };
    const std::uint32_t                                          id = 1558 + tier;
    const std::array<bahamut::map::AchievementProgressChange, 1> seed{ { { id, thresholds[tier] - 9, 0, thresholds[tier], false } } };
    REQUIRE(bahamut::map::SaveCharacterAchievementProgress(0x100, seed).save.Succeeded());
    run.Start();
    run.Succeed();
    REQUIRE(run.player.CompleteZoneIn().succeeded);
    run.Claim(run.player);
    CHECK(run.Cargo(id) == thresholds[tier]);
    const auto summary = bahamut::map::GetAchievementSummary(0x100);
    REQUIRE(summary.Succeeded());
    CHECK(std::find(summary.summary->latestAchievementIds.begin(), summary.summary->latestAchievementIds.end(), id) != summary.summary->latestAchievementIds.end());
    CHECK_FALSE(run.Session().pendingCaravanResult);
}

TEST_CASE("Caravan retry reuses cargo targets after an uncertain save", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    run.Succeed();
    auto& pending              = *run.Session().pendingCaravanResult;
    pending.achievementTargets = std::array<std::uint32_t, 5>{ 9, 9, 9, 9, 9 };
    std::array<bahamut::map::AchievementProgressChange, 5> saved{};
    for (std::size_t index = 0; index < saved.size(); ++index)
    {
        saved[index] = { 1558 + static_cast<std::uint32_t>(index), 9, 0, 0, false };
    }
    REQUIRE(bahamut::map::SaveCharacterAchievementProgress(0x100, saved).save.Succeeded());
    REQUIRE(run.player.CompleteZoneIn().succeeded);
    run.Claim(run.player);
    CHECK_FALSE(run.Session().pendingCaravanResult);
    for (std::uint32_t id = 1558; id <= 1562; ++id)
    {
        CHECK(run.Cargo(id) == 9);
    }
}

TEST_CASE("Caravan disconnect drops unclaimed results and retains claimed cargo", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    const bool claim = GENERATE(false, true);
    run.Start();
    run.Succeed();
    REQUIRE(run.Session().pendingCaravanResult);
    REQUIRE(run.player.CompleteZoneIn().succeeded);
    if (claim)
    {
        run.Claim(run.player);
    }
    bahamut::ipc::SessionEnd end;
    end.sessionId                   = 0x100;
    end.worldRegistrationGeneration = run.Session().worldRegistrationGeneration;
    REQUIRE(run.app.Runtime().ProcessSessionEnd(end).Succeeded());
    REQUIRE(run.player.Login().succeeded);
    REQUIRE(run.player.CompleteZoneIn().succeeded);
    CHECK_FALSE(run.Session().pendingCaravanResult);
    for (std::uint32_t id = 1558; id <= 1562; ++id)
    {
        CHECK(run.Cargo(id) == (claim ? 9U : 0U));
    }
}

TEST_CASE("Caravan destruction fails before progress can succeed", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    const auto escort = run.Escort();
    run.Tick(8000);
    run.ClearWave();
    run.Tick(8000);
    run.ClearWave();
    run.app.Runtime().Mobs().GetOrCreate(escort).SetHp(0);
    run.Tick(8000);
    CHECK_FALSE(run.Running());
    CHECK_FALSE(run.Session().pendingCaravanResult);
    CHECK(run.Cargo() == 0);
    CHECK(run.app.Runtime().Mobs().Get(escort) == nullptr);
    CHECK(run.player.CurrentPrivateAreaName().empty());
}

TEST_CASE("Caravan timeout also cleans up a client that never arrives", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    const bool arrive = GENERATE(true, false);
    run.Start(arrive);
    const auto escort = run.Escort();
    run.Tick(300000);
    CHECK_FALSE(run.Running());
    CHECK_FALSE(run.Session().pendingCaravanResult);
    CHECK(run.Cargo() == 0);
    CHECK(run.app.Runtime().Mobs().Get(escort) == nullptr);
    CHECK(run.player.CurrentPrivateAreaName().empty());
}

TEST_CASE("Caravan manager abandons its owned run", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    const auto& actors  = run.Area().spawnedActors;
    const auto  manager = std::find_if(actors.begin(), actors.end(), [](const auto& actor)
                                       {
                                          return actor.uniqueId == "Caravan_Manager";
                                       });
    REQUIRE(manager != actors.end());
    REQUIRE(run.player.StartEvent(manager->actorId, "talkDefault", 1).succeeded);
    REQUIRE(run.player.UpdateEvent(0, std::nullopt, { 0, 0, 0, 0, 1 }).succeeded);
    CHECK_FALSE(run.Running());
    CHECK_FALSE(run.Session().pendingCaravanResult);
    CHECK(run.Cargo() == 0);
}

TEST_CASE("Caravan disconnect releases actors and admits a new run", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    const auto               escort = run.Escort();
    bahamut::ipc::SessionEnd end;
    end.sessionId                   = 0x100;
    end.worldRegistrationGeneration = run.Session().worldRegistrationGeneration;
    REQUIRE(run.app.Runtime().ProcessSessionEnd(end).Succeeded());
    CHECK(run.app.Runtime().Mobs().Get(escort) == nullptr);
    REQUIRE(run.player.Login().succeeded);
    REQUIRE(run.player.CompleteZoneIn().succeeded);
    REQUIRE(run.player.GotoZone(130, 1121.300, 45.470, -913.200));
    run.Start();
    CHECK(run.Running());
}

TEST_CASE("Caravan refuses a second concurrent run", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    const auto areaId = run.Area().contentAreaId;
    const auto escort = run.Escort();
    // A stale admission snapshot must still hit the native active-area guard.
    auto& character = *run.Session().character;
    character.currentPrivateArea.reset();
    character.currentPrivateAreaType    = 0;
    character.currentContentInstanceId  = 0;
    run.Session().currentContentGroupId = 0;
    run.player.SeedStreamedActor(run.manager);
    REQUIRE(run.player.StartEvent(run.manager, "talkDefault", 1).succeeded);
    const auto accepted = run.player.UpdateEvent(0, std::nullopt, { 0, 0, 0, 0, 1 });
    CHECK_FALSE(accepted.succeeded);
    CHECK(run.Area().contentAreaId == areaId);
    CHECK(run.Escort() == escort);
    CHECK(std::count_if(run.Session().contentAreas.begin(), run.Session().contentAreas.end(), [](const auto& area)
                        {
                            return !area.isFinished;
                        }) == 1);
}

TEST_CASE("Caravan KO and zone exit fail without reward", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    SECTION("owner KO")
    {
        run.player.SetHp(0);
    }
    SECTION("owner leaves the zone")
    {
        REQUIRE(run.player.GotoZone(129));
    }
    run.Tick(1000);
    CHECK_FALSE(run.Running());
    CHECK_FALSE(run.Session().pendingCaravanResult);
    CHECK(run.Cargo() == 0);
}

TEST_CASE("Caravan party participants share rewards and teardown", "[map][caravan][lua][database][party][map-runtime-caravan]")
{
    CaravanRun                run;
    bahamut::test::PlayerSpec spec;
    spec.sessionId      = 0x200;
    spec.name           = "Caravan Helper";
    spec.zoneId         = 130;
    spec.position       = { 1123.300, 45.470, -913.200, 1.100 };
    spec.mainSkill      = 2;
    spec.mainSkillLevel = 25;
    auto character      = bahamut::test::MakeTestCharacter(spec);
    character.gcCurrent = 1;
    run.app.RegisterCharacter(std::move(character));
    bahamut::test::TestPlayer helper(run.app, 0x200);
    REQUIRE(helper.Login().succeeded);
    REQUIRE(helper.CompleteZoneIn().succeeded);
    bahamut::ipc::PartySync sync;
    sync.sessionId      = 0x100;
    sync.partyGroupId   = 0xCA4A0000ULL;
    sync.ownerActorId   = 0x100;
    sync.memberActorIds = { 0x100, 0x200 };
    REQUIRE(run.app.Runtime().Social().ProcessPartySync(sync).Succeeded());
    run.Start();
    REQUIRE(helper.CompleteZoneIn().succeeded);
    REQUIRE(run.Area().participants.size() == 1);

    SECTION("a member that loads after the owner takes every step once")
    {
        const auto director = run.Area().directorActorId;
        const auto finish   = run.Area().caravanFinishTime;
        const auto drain    = [&helper, director, finish]
        {
            return SentSteps(helper.DrainPendingSessionSends().clientSends, director, finish);
        };
        CHECK(drain().empty());
        run.Tick(0);
        CHECK(drain() == Steps{ 40, 70 });
        run.Tick(1000);
        CHECK(drain().empty());
        SECTION("success")
        {
            run.Tick(7000);
            run.ClearWave();
            run.Tick(8000);
            run.ClearWave();
            run.Tick(8000);
            CHECK(drain() == Steps{ 80 });
        }
        SECTION("failure with the member down")
        {
            helper.SetHp(0);
            run.app.Runtime().Mobs().GetOrCreate(run.Escort()).SetHp(0);
            run.Tick(1000);
            CHECK(drain() == Steps{ 90 });
        }
        CHECK_FALSE(run.Running());
    }
    SECTION("successful escort stores a separate claim for each participant")
    {
        auto* member = run.app.Runtime().Sessions().GetSession(0x200);
        REQUIRE(member != nullptr);
        run.Succeed();
        CHECK_FALSE(run.Running());
        CHECK_FALSE(member->contentParticipation.has_value());
        REQUIRE(member->pendingCaravanResult);
        CHECK(member->pendingCaravanResult->cargo == 9);
        CHECK(run.Cargo(1558, 0x200) == 0);
        REQUIRE(helper.CompleteZoneIn().succeeded);
        run.Claim(helper);
        CHECK_FALSE(member->pendingCaravanResult);
        CHECK(run.Cargo(1558, 0x200) == 9);
        CHECK(run.Cargo() == 0);
        REQUIRE(run.Session().pendingCaravanResult);
        run.Tick(1000);
        CHECK(run.Cargo(1558, 0x200) == 9);
    }
    SECTION("pending owner and participant cargo accumulate on another escort")
    {
        auto* member = run.app.Runtime().Sessions().GetSession(0x200);
        REQUIRE(member != nullptr);
        run.Succeed();
        REQUIRE(run.Session().pendingCaravanResult);
        REQUIRE(member->pendingCaravanResult);
        CHECK(run.Session().pendingCaravanResult->cargo == 9);
        CHECK(member->pendingCaravanResult->cargo == 9);
        REQUIRE(run.player.CompleteZoneIn().succeeded);
        REQUIRE(helper.CompleteZoneIn().succeeded);
        run.Start();
        REQUIRE(helper.CompleteZoneIn().succeeded);
        run.Succeed();
        REQUIRE(run.Session().pendingCaravanResult);
        REQUIRE(member->pendingCaravanResult);
        CHECK(run.Session().pendingCaravanResult->cargo == 18);
        CHECK(member->pendingCaravanResult->cargo == 18);
        CHECK_FALSE(run.Session().pendingCaravanResult->achievementTargets);
        CHECK_FALSE(member->pendingCaravanResult->achievementTargets);
        REQUIRE(run.player.CompleteZoneIn().succeeded);
        REQUIRE(helper.CompleteZoneIn().succeeded);
        run.Claim(run.player);
        run.Claim(helper);
        CHECK_FALSE(run.Session().pendingCaravanResult);
        CHECK_FALSE(member->pendingCaravanResult);
        for (std::uint32_t id = 1558; id <= 1562; ++id)
        {
            CHECK(run.Cargo(id) == 18);
            CHECK(run.Cargo(id, 0x200) == 18);
        }
        run.Claim(run.player);
        run.Claim(helper);
        CHECK(run.Cargo() == 18);
        CHECK(run.Cargo(1558, 0x200) == 18);
    }
    SECTION("participant disconnect detaches only that participant")
    {
        auto* member = run.app.Runtime().Sessions().GetSession(0x200);
        REQUIRE(member != nullptr);
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = 0x200;
        end.worldRegistrationGeneration = member->worldRegistrationGeneration;
        REQUIRE(run.app.Runtime().ProcessSessionEnd(end).Succeeded());
        CHECK(run.Running());
        CHECK(run.Area().participants.empty());
    }
    SECTION("owner disconnect returns the participant")
    {
        const auto               escort = run.Escort();
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = 0x100;
        end.worldRegistrationGeneration = run.Session().worldRegistrationGeneration;
        REQUIRE(run.app.Runtime().ProcessSessionEnd(end).Succeeded());
        const auto* member = run.app.Runtime().Sessions().GetSession(0x200);
        REQUIRE(member != nullptr);
        CHECK_FALSE(member->contentParticipation.has_value());
        CHECK(helper.CurrentPrivateAreaName().empty());
        CHECK(run.app.Runtime().Mobs().Get(escort) == nullptr);
    }
}

TEST_CASE("Independent caravans isolate repeated Director actor ids", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    bahamut::test::PlayerSpec spec;
    spec.sessionId      = 0x200;
    spec.name           = "Caravan Other";
    spec.zoneId         = 130;
    spec.position       = { 1123.300, 45.470, -913.200, 1.100 };
    spec.mainSkill      = 2;
    spec.mainSkillLevel = 25;
    auto character      = bahamut::test::MakeTestCharacter(spec);
    character.gcCurrent = 1;
    run.app.RegisterCharacter(std::move(character));
    bahamut::test::TestPlayer other(run.app, 0x200);
    REQUIRE(other.Login().succeeded);
    REQUIRE(other.CompleteZoneIn().succeeded);
    REQUIRE(other.StartEvent(run.manager, "talkDefault", 1).succeeded);
    REQUIRE(other.UpdateEvent(0, std::nullopt, { 0, 0, 0, 0, 1 }).succeeded);
    REQUIRE(other.CompleteZoneIn().succeeded);
    auto* peer = run.app.Runtime().Sessions().GetSession(0x200);
    REQUIRE(peer != nullptr);
    REQUIRE(peer->contentAreas.size() == 1);
    const auto& secondArea = peer->contentAreas.front();
    CHECK(secondArea.directorActorId == run.Area().directorActorId);
    CHECK(secondArea.instanceSlot != run.Area().instanceSlot);
    run.Tick(0);
    run.app.Runtime().Mobs().GetOrCreate(run.Escort()).SetHp(0);
    run.Tick(1000);
    CHECK_FALSE(run.Running());
    REQUIRE(peer->contentAreas.size() == 1);
    CHECK_FALSE(peer->contentAreas.front().isFinished);
    CHECK(peer->contentAreas.front().caravanProgress == 4);
}
