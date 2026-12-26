#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "harness/achievement_categories.h"
#include "harness/test_application.h"
#include "harness/test_player.h"

#include "actor/achievement_data.h"
#include "actor/character_state.h"
#include "common/db/fake_database.h"
#include "db/database.h"
#include "grand_company.h"
#include "hash/murmur2.h"
#include "inventory/item_operations.h"
#include "inventory/item_persistence.h"
#include "ipc_structs.h"
#include "map/map_runtime_social.h"
#include "map_runtime.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/opcodes.h"
#include "session_lifecycle.h"
#include "zone/zone_in_dispatch.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{

constexpr std::uint32_t kGreens       = 3011317;
constexpr std::uint32_t kIngot        = 10002011;
constexpr std::uint32_t kStormSeal    = 1000201;
constexpr std::size_t   kBagSlots     = 200;
constexpr std::uint32_t kIngotPerSlot = 99;

void SeedItem(bahamut::map::CharacterCore& character, std::uint16_t packageId, std::uint32_t itemId, std::uint32_t quantity)
{
    for (auto& package : character.itemPackages)
    {
        if (package.packageId == packageId)
        {
            package.items.push_back({ 0U, itemId, quantity, 1U, std::nullopt, std::nullopt });
            return;
        }
    }
    FAIL("missing item package");
}

void FillBag(bahamut::map::CharacterCore& character, std::size_t slots = kBagSlots)
{
    for (std::size_t slot = 0; slot < slots; ++slot)
    {
        SeedItem(character, bahamut::map::kCharacterItemPackageNormal, kIngot, kIngotPerSlot);
    }
}

class CaravanRun
{
public:
    explicit CaravanRun(const std::function<void(bahamut::map::CharacterCore&)>& seed = {}, bool highLevel = false)
    : app(bahamut::test::ProductionMapStaticData())
    , player(app, 0x100)
    , high(highLevel)
    {
        bahamut::test::PlayerSpec spec;
        spec.zoneId           = high ? 129U : 130U;
        spec.position         = high ? bahamut::map::CharacterPosition{ -1009.000, 61.700, -1125.100, 0.000 }
                                     : bahamut::map::CharacterPosition{ 1121.300, 45.470, -913.200, 1.100 };
        spec.mainSkill        = 2;
        spec.mainSkillLevel   = 25;
        spec.gmLevel          = 3;
        auto character        = bahamut::test::MakeTestCharacter(spec);
        character.gcCurrent   = 1;
        character.gcRankLimsa = 11;
        if (seed)
        {
            seed(character);
        }
        app.RegisterCharacter(std::move(character));
        REQUIRE(player.Login().succeeded);
        REQUIRE(player.CompleteZoneIn().succeeded);
        app.Runtime().EnableAchievementLookup();
        manager = bahamut::test::ProductionScriptActorId(spec.zoneId, high ? "Storm_Sergeant_Larille" : "Storm_Friont");
        REQUIRE(manager != 0);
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
        // One third of the route at speed 5.
        const std::uint64_t leg = high ? 10000 : 8000;
        Tick(leg);
        ClearWave();
        Tick(leg);
        ClearWave();
        Tick(leg);
        REQUIRE(Running());
        Leader();
    }

    const bahamut::map::MapContentActorState& Leader()
    {
        for (const auto& actor : Area().spawnedActors)
        {
            if (actor.uniqueId == "Caravan_Leader")
            {
                return actor;
            }
        }
        FAIL("caravan has no leader");
        return Area().spawnedActors.front();
    }

    // Lets the clock close a successful run, then lands the owner.
    void RunOutClock()
    {
        Tick(300000);
        REQUIRE_FALSE(Running());
        REQUIRE(player.CompleteZoneIn().succeeded);
    }

    // Talks to the leader. Answering the return prompt with yes leaves the area.
    bahamut::test::EventCallResult Claim(bahamut::test::TestPlayer& claimant, bool leave = false)
    {
        const auto leader = Leader().actorId;
        REQUIRE(claimant.StartEvent(leader, "talkDefault", 1).succeeded);
        const std::vector<std::uint8_t> answer{ 0, 0, 0, 0, static_cast<std::uint8_t>(leave ? 1 : 2) };
        auto                            answered = claimant.UpdateEvent(0, std::nullopt, answer);
        REQUIRE(answered.succeeded);
        return answered;
    }

    std::uint64_t Seals(std::uint32_t company = 1, std::uint32_t sessionId = 0x100)
    {
        auto* session = app.Runtime().Sessions().GetSession(sessionId);
        REQUIRE(session != nullptr);
        return bahamut::map::GrandCompanySealBalance(*session->character, company);
    }

    std::uint32_t Greens()
    {
        return player.ItemCount(bahamut::map::kCharacterItemPackageNormal, kGreens);
    }

    void TakeFromBag(std::uint32_t itemId, std::uint32_t quantity)
    {
        using namespace bahamut::map;
        CharacterCore      copy = *Session().character;
        InventoryOperation removal;
        removal.kind      = InventoryOperationKind::RemoveItem;
        removal.packageId = kCharacterItemPackageNormal;
        removal.itemId    = itemId;
        removal.quantity  = quantity;
        removal.quality   = 1;
        const std::array operations{ removal };
        const auto       changed = ApplyInventoryOperations(copy, 0x100, operations);
        REQUIRE(changed.Succeeded());
        const auto saved = RunCharacterTransaction(0x100, [&changed]
                                                   {
                                                       return WriteItemChangesInCurrentTransaction(0x100, changed.stateChanges);
                                                   });
        REQUIRE(saved.outcome == InventorySaveResult::Saved);
        Session().character->itemPackages = std::move(copy.itemPackages);
    }

    // Runs the inventory resync an unconfirmed save asks for.
    void Reload()
    {
        app.Runtime().TickInventoryReload();
        app.Runtime().TickInventoryReload();
        REQUIRE(Session().airshipInventoryStatus == bahamut::map::AirshipInventoryStatus::Current);
    }

    bahamut::test::TestApplication app;
    bahamut::test::TestPlayer      player;
    bool                           high    = false;
    std::uint32_t                  manager = 0;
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

bool SentFullBag(const std::vector<SentPacket>& packets)
{
    using namespace bahamut::protocol::map;
    const auto expected = BuildGameMessageWithoutActorPacket(0x5FF80001, 0x5FF80001, 60022, kMessageTypeSystem);
    REQUIRE(expected);
    return std::any_of(packets.begin(), packets.end(), [&expected](const auto& packet)
                       {
                           return packet.opcode == expected->GameOpcode().value_or(0) && packet.payload.size() >= expected->payload.size() &&
                                  std::equal(expected->payload.begin(), expected->payload.end(), packet.payload.begin());
                       });
}

// Fails one payment at its claim write, or drops the reply to its commit, which may not have landed.
class ClaimFault final : public bahamut::db::Database
{
public:
    ClaimFault(bahamut::db::Database& database, bool loseReply, bool commitLands = true)
    : database_(database)
    , loseReply_(loseReply)
    , commitLands_(commitLands)
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(
        const std::string& sql, const std::vector<bahamut::db::BoundValue>& params) override
    {
        const bool claimWrite = !fired_ && sql == bahamut::map::kSetGenericCharacterVarSql;
        if (claimWrite && !loseReply_)
        {
            fired_ = true;
            bahamut::db::detail::SetLastErrorNumber(1U);
            return nullptr;
        }
        const bool commitLost = !commitLands_ && armed_ && !fired_ && sql == "COMMIT";
        auto       result     = database_.Execute(commitLost ? "ROLLBACK" : sql, params);
        armed_                = armed_ || claimWrite;
        if (result && armed_ && !fired_ && sql == "COMMIT")
        {
            fired_ = true;
            bahamut::db::detail::SetLastErrorNumber(2013U);
            return nullptr;
        }
        return result;
    }

    std::string GetVersion() override
    {
        return database_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return database_.GetDriverVersion();
    }

private:
    bahamut::db::Database& database_;
    bool                   loseReply_;
    bool                   commitLands_;
    bool                   armed_ = false;
    bool                   fired_ = false;
};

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
        CHECK(drain() == Steps{ 80 });
        run.Tick(300000);
        CHECK(drain().empty());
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

TEST_CASE("Caravan leader pays cargo once and returns a player on request", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    const auto escort = run.Escort();
    const auto before = run.Experience();
    run.Succeed();
    CHECK(run.Leader().actorClassId == 1500290U);
    CHECK(run.player.CurrentPrivateAreaName() == "SimpleContentCaravan");
    CHECK(run.Experience() == before);
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->cargo == 9);
    CHECK(run.Session().pendingCaravanResult->seals == 50);
    CHECK(run.Cargo() == 0);
    CHECK(run.Seals() == 0);

    run.Claim(run.player);
    CHECK_FALSE(run.Session().pendingCaravanResult);
    CHECK(run.Seals() == 50);
    for (std::uint32_t id = 1558; id <= 1562; ++id)
    {
        CHECK(run.Cargo(id) == 9);
    }
    run.Tick(1000);
    CHECK(run.Running());
    CHECK(run.player.CurrentPrivateAreaName() == "SimpleContentCaravan");

    const auto director = run.Area().directorActorId;
    const auto left     = run.Claim(run.player, true);
    CHECK(run.Cargo() == 9);
    CHECK(run.Seals() == 50);
    CHECK(run.Greens() == 0);
    CHECK(run.Experience() == before);
    CHECK(run.player.CurrentPrivateAreaName().empty());
    const auto landed = run.player.CompleteZoneIn();
    REQUIRE(landed.succeeded);
    // The public zone-in must not bring the caravan Director back.
    for (const auto* packets : { &left.clientSends, &left.zoneInClientSends, &landed.clientSends, &landed.zoneInClientSends })
    {
        CHECK(std::none_of(packets->begin(), packets->end(), [director](const auto& packet)
                           {
                               return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                                      packet.sourceId == director;
                           }));
    }
    run.Tick(1000);
    CHECK_FALSE(run.Running());
    CHECK(run.app.Runtime().Mobs().Get(escort) == nullptr);
}

TEST_CASE("Caravan success keeps the area open until the clock runs out", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    run.Succeed();
    run.Tick(1000);
    CHECK(run.Running());
    run.RunOutClock();
    CHECK(run.player.CurrentPrivateAreaName().empty());
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->cargo == 9);
    CHECK_FALSE(run.Session().pendingCaravanResult->claimSequence);
    for (std::uint32_t id = 1558; id <= 1562; ++id)
    {
        CHECK(run.Cargo(id) == 0);
    }
    run.Start();
    run.Succeed();
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->cargo == 18);
    CHECK(run.Session().pendingCaravanResult->seals == 100);
    CHECK(run.Session().pendingCaravanResult->runCargo == 9);
    run.Claim(run.player);
    CHECK(run.Seals() == 100);
    CHECK(run.Cargo() == 18);
}

TEST_CASE("Caravan cargo claims complete achievement tiers", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun                                                   run;
    const auto                                                   tier = GENERATE(std::uint32_t{ 0 }, std::uint32_t{ 1 }, std::uint32_t{ 2 }, std::uint32_t{ 3 }, std::uint32_t{ 4 });
    constexpr std::array<std::uint32_t, 5>                       thresholds{ 100, 500, 1000, 5000, 10000 };
    const std::uint32_t                                          id = 1558 + tier;
    const std::array<bahamut::map::AchievementProgressChange, 1> seed{ { { id, thresholds[tier] - 9, 0, thresholds[tier], false } } };
    bahamut::test::UnlockAchievementCategories(0x100, { 1500 });
    REQUIRE(bahamut::map::SaveCharacterAchievementProgress(0x100, seed).save.Succeeded());
    run.Start();
    run.Succeed();
    run.Claim(run.player);
    CHECK(run.Cargo(id) == thresholds[tier]);
    const auto summary = bahamut::map::GetAchievementSummary(0x100);
    REQUIRE(summary.Succeeded());
    CHECK(std::find(summary.summary->latestAchievementIds.begin(), summary.summary->latestAchievementIds.end(), id) != summary.summary->latestAchievementIds.end());
    CHECK_FALSE(run.Session().pendingCaravanResult);
}

TEST_CASE("Caravan high level route pays the high seal amounts", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run({}, true);
    run.Start();
    run.Succeed();
    // The leader must reach the client, not only the content area.
    const auto leader = run.Leader().actorId;
    const auto sends  = run.app.Runtime().DrainPendingSessionSends(0x100);
    CHECK(std::any_of(sends.begin(), sends.end(), [leader](const auto& packet)
                      {
                          return packet.header.sourceId == leader &&
                                 packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::AddActor);
                      }));
    run.Claim(run.player);
    CHECK(run.Seals() == 150);
    CHECK_FALSE(run.Session().pendingCaravanResult);
}

TEST_CASE("Caravan seals over the rank cap stay pending and keep cargo progress", "[map][caravan][lua][database][map-runtime-caravan]")
{
    const auto held = GENERATE(std::uint32_t{ 9950 }, std::uint32_t{ 9951 });
    CaravanRun run([held](bahamut::map::CharacterCore& character)
                   {
                       SeedItem(character, bahamut::map::kCharacterItemPackageCurrencyCrystals, kStormSeal, held);
                   });
    run.Start();
    run.Succeed();
    run.Claim(run.player);
    CHECK(run.Cargo() == 9);
    if (held == 9950)
    {
        CHECK(run.Seals() == 10000);
        CHECK_FALSE(run.Session().pendingCaravanResult);
    }
    else
    {
        CHECK(run.Seals() == 9951);
        REQUIRE(run.Session().pendingCaravanResult);
        CHECK(run.Session().pendingCaravanResult->seals == 50);
        CHECK(run.Session().pendingCaravanResult->cargo == 0);
    }
}

TEST_CASE("Caravan claim retry pays exactly once", "[map][caravan][lua][database][map-runtime-caravan]")
{
    const bool loseReply = GENERATE(true, false);
    const bool completed = GENERATE(false, true);
    CaravanRun run;
    if (completed)
    {
        std::array<bahamut::map::AchievementProgressChange, 5> done{};
        for (std::size_t index = 0; index < done.size(); ++index)
        {
            done[index] = { 1558 + static_cast<std::uint32_t>(index), 1, 0, 1, false };
        }
        REQUIRE(bahamut::map::SaveCharacterAchievementProgress(0x100, done).save.Succeeded());
    }
    const std::uint32_t cargo = completed ? 1U : 9U;
    run.Start();
    run.Succeed();
    {
        ClaimFault                                        fault(bahamut::db::GetDatabase(), loseReply);
        const bahamut::db::testing::ScopedDatabaseInstall install(&fault);
        run.Claim(run.player);
    }
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->claimSequence.has_value() == loseReply);
    if (loseReply)
    {
        run.Reload();
        CHECK(run.Seals() == 50);
    }
    else
    {
        CHECK(run.Seals() == 0);
        CHECK(run.Cargo() == (completed ? 1U : 0U));
    }
    run.Claim(run.player);
    CHECK_FALSE(run.Session().pendingCaravanResult);
    CHECK(run.Seals() == 50);
    CHECK(run.Cargo() == cargo);
}

TEST_CASE("Caravan run after an unconfirmed claim is paid once", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    run.Start();
    run.Succeed();
    {
        ClaimFault                                        fault(bahamut::db::GetDatabase(), true);
        const bahamut::db::testing::ScopedDatabaseInstall install(&fault);
        run.Claim(run.player);
    }
    run.Reload();
    run.RunOutClock();
    run.Start();
    run.Succeed();
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->seals == 100);
    run.Claim(run.player);
    CHECK_FALSE(run.Session().pendingCaravanResult);
    CHECK(run.Seals() == 100);
    CHECK(run.Cargo() == 18);
}

TEST_CASE("Caravan retry of an unsaved claim pays its own parts before later runs", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run([](bahamut::map::CharacterCore& character)
                   {
                       SeedItem(character, bahamut::map::kCharacterItemPackageCurrencyCrystals, kStormSeal, 9950);
                   });
    run.Start();
    run.Succeed();
    {
        ClaimFault                                        fault(bahamut::db::GetDatabase(), true, false);
        const bahamut::db::testing::ScopedDatabaseInstall install(&fault);
        run.Claim(run.player);
    }
    run.Reload();
    CHECK(run.Seals() == 9950);
    run.RunOutClock();
    run.Start();
    run.Succeed();
    run.Claim(run.player);
    CHECK(run.Seals() == 10000);
    CHECK(run.Cargo() == 18);
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->seals == 50);
    CHECK(run.Session().pendingCaravanResult->cargo == 0);
}

TEST_CASE("Caravan failure pays greens once to the player in the area", "[map][caravan][lua][database][map-runtime-caravan]")
{
    const auto failure = GENERATE(0, 1, 2);
    const bool high    = GENERATE(false, true);
    CaravanRun run({}, high);
    run.Start();
    const auto before = run.Experience();
    if (failure == 0)
    {
        run.app.Runtime().Mobs().GetOrCreate(run.Escort()).SetHp(0);
        run.Tick(1000);
    }
    else if (failure == 1)
    {
        run.Tick(300000);
    }
    else
    {
        run.player.SetHp(0);
        run.Tick(1000);
    }
    CHECK_FALSE(run.Running());
    CHECK(run.Greens() == (high ? 12U : 8U));
    CHECK_FALSE(run.Session().pendingCaravanResult);
    CHECK(run.Experience() == before);
    CHECK(run.Seals() == 0);
    CHECK(run.Cargo() == 0);
    run.Tick(1000);
    CHECK(run.Greens() == (high ? 12U : 8U));
}

TEST_CASE("Caravan greens wait for bag space and the issuing manager", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run([](bahamut::map::CharacterCore& character)
                   {
                       FillBag(character);
                   });
    run.Start();
    static_cast<void>(run.player.DrainPendingSessionSends());
    run.app.Runtime().Mobs().GetOrCreate(run.Escort()).SetHp(0);
    run.Tick(1000);
    CHECK_FALSE(run.Running());
    CHECK(run.Greens() == 0);
    CHECK(SentFullBag(run.player.DrainPendingSessionSends().clientSends));
    REQUIRE(run.Session().pendingCaravanResult);
    CHECK(run.Session().pendingCaravanResult->greens == 8);
    REQUIRE(run.player.CompleteZoneIn().succeeded);

    run.TakeFromBag(kIngot, kIngotPerSlot);
    REQUIRE(run.player.StartEvent(run.manager, "talkDefault", 1).succeeded);
    CHECK(run.Greens() == 8);
    CHECK_FALSE(run.Session().pendingCaravanResult);
}

TEST_CASE("Caravan greens join a partial stack in a full bag", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run([](bahamut::map::CharacterCore& character)
                   {
                       FillBag(character, kBagSlots - 1);
                       SeedItem(character, bahamut::map::kCharacterItemPackageNormal, kGreens, 91);
                   });
    run.Start();
    run.app.Runtime().Mobs().GetOrCreate(run.Escort()).SetHp(0);
    run.Tick(1000);
    CHECK(run.Greens() == 99);
    CHECK_FALSE(run.Session().pendingCaravanResult);
}

TEST_CASE("Caravan disconnect drops unclaimed results and retains claimed cargo", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun run;
    const bool claim = GENERATE(false, true);
    run.Start();
    run.Succeed();
    REQUIRE(run.Session().pendingCaravanResult);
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
    CHECK(run.Greens() == 8);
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
    CHECK(run.Greens() == (arrive ? 8U : 0U));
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
    CHECK(run.Greens() == 0);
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

TEST_CASE("Caravan KO and zone exit fail without a success reward", "[map][caravan][lua][database][map-runtime-caravan]")
{
    CaravanRun    run;
    std::uint32_t greens = 0;
    run.Start();
    SECTION("owner KO")
    {
        run.player.SetHp(0);
        greens = 8;
    }
    SECTION("owner leaves the zone")
    {
        REQUIRE(run.player.GotoZone(129));
    }
    run.Tick(1000);
    CHECK_FALSE(run.Running());
    CHECK_FALSE(run.Session().pendingCaravanResult);
    CHECK(run.Cargo() == 0);
    CHECK(run.Greens() == greens);
}

TEST_CASE("Caravan party participants share rewards and teardown", "[map][caravan][lua][database][party][map-runtime-caravan]")
{
    CaravanRun                run;
    bahamut::test::PlayerSpec spec;
    spec.sessionId           = 0x200;
    spec.name                = "Caravan Helper";
    spec.zoneId              = 130;
    spec.position            = { 1123.300, 45.470, -913.200, 1.100 };
    spec.mainSkill           = 2;
    spec.mainSkillLevel      = 25;
    const auto company       = GENERATE(std::uint8_t{ 1 }, std::uint8_t{ 2 }, std::uint8_t{ 0 });
    auto       character     = bahamut::test::MakeTestCharacter(spec);
    character.gcCurrent      = company;
    character.gcRankLimsa    = 11;
    character.gcRankGridania = 11;
    run.app.RegisterCharacter(std::move(character));
    bahamut::test::TestPlayer helper(run.app, 0x200);
    const auto                greens = [&helper]
    {
        return helper.ItemCount(bahamut::map::kCharacterItemPackageNormal, kGreens);
    };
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
            run.Tick(300000);
        }
        SECTION("failure with the member down")
        {
            helper.SetHp(0);
            run.app.Runtime().Mobs().GetOrCreate(run.Escort()).SetHp(0);
            run.Tick(1000);
            CHECK(drain() == Steps{ 90 });
            CHECK(greens() == 8);
            CHECK(run.Greens() == 8);
        }
        SECTION("failure with one member's save refused")
        {
            {
                ClaimFault                                        fault(bahamut::db::GetDatabase(), false);
                const bahamut::db::testing::ScopedDatabaseInstall install(&fault);
                run.app.Runtime().Mobs().GetOrCreate(run.Escort()).SetHp(0);
                run.Tick(1000);
            }
            CHECK(run.Greens() == 0);
            CHECK(greens() == 8);
            REQUIRE(run.Session().pendingCaravanResult);
            CHECK(run.Session().pendingCaravanResult->greens == 8);
            CHECK(run.player.CurrentPrivateAreaName().empty());
            CHECK(helper.CurrentPrivateAreaName().empty());
        }
        CHECK_FALSE(run.Running());
    }
    SECTION("successful escort stores a separate claim for each participant")
    {
        auto* member = run.app.Runtime().Sessions().GetSession(0x200);
        REQUIRE(member != nullptr);
        run.Succeed();
        CHECK(member->contentParticipation.has_value());
        REQUIRE(member->pendingCaravanResult);
        CHECK(member->pendingCaravanResult->cargo == 9);
        CHECK(run.Cargo(1558, 0x200) == 0);
        run.Claim(helper);
        CHECK_FALSE(member->pendingCaravanResult);
        CHECK(run.Cargo(1558, 0x200) == 9);
        CHECK(run.Seals(1, 0x200) == (company == 1 ? 50U : 0U));
        CHECK(run.Seals(2, 0x200) == (company == 2 ? 50U : 0U));
        CHECK(run.Seals() == 0);
        CHECK(run.Cargo() == 0);
        REQUIRE(run.Session().pendingCaravanResult);
        run.Claim(helper, true);
        CHECK_FALSE(member->contentParticipation.has_value());
        CHECK(helper.CurrentPrivateAreaName().empty());
        run.Tick(1000);
        CHECK(run.Running());
        CHECK(run.Cargo(1558, 0x200) == 9);
    }
    SECTION("the owner leaving keeps a participant at the leader")
    {
        auto* member = run.app.Runtime().Sessions().GetSession(0x200);
        REQUIRE(member != nullptr);
        run.Succeed();
        run.Claim(run.player, true);
        CHECK(run.player.CurrentPrivateAreaName().empty());
        REQUIRE(run.player.CompleteZoneIn().succeeded);
        run.Tick(1000);
        CHECK(run.Running());
        CHECK(member->contentParticipation.has_value());
        CHECK(helper.CurrentPrivateAreaName() == "SimpleContentCaravan");
        run.Claim(helper, true);
        CHECK(run.Cargo(1558, 0x200) == 9);
        CHECK(helper.CurrentPrivateAreaName().empty());
        REQUIRE(helper.CompleteZoneIn().succeeded);
        run.Tick(1000);
        CHECK_FALSE(run.Running());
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
        run.RunOutClock();
        REQUIRE(helper.CompleteZoneIn().succeeded);
        run.Start();
        REQUIRE(helper.CompleteZoneIn().succeeded);
        run.Succeed();
        REQUIRE(run.Session().pendingCaravanResult);
        REQUIRE(member->pendingCaravanResult);
        CHECK(run.Session().pendingCaravanResult->cargo == 18);
        CHECK(member->pendingCaravanResult->cargo == 18);
        CHECK_FALSE(run.Session().pendingCaravanResult->claimSequence);
        CHECK_FALSE(member->pendingCaravanResult->claimSequence);
        run.Claim(run.player);
        run.Claim(helper);
        CHECK_FALSE(run.Session().pendingCaravanResult);
        CHECK_FALSE(member->pendingCaravanResult);
        for (std::uint32_t id = 1558; id <= 1562; ++id)
        {
            CHECK(run.Cargo(id) == 18);
            CHECK(run.Cargo(id, 0x200) == 18);
        }
        CHECK(run.Seals() == 100);
        CHECK(run.Seals(1, 0x200) == (company == 1 ? 100U : 0U));
        CHECK(run.Seals(2, 0x200) == (company == 2 ? 100U : 0U));
        run.Claim(run.player);
        run.Claim(helper);
        CHECK(run.Cargo() == 18);
        CHECK(run.Cargo(1558, 0x200) == 18);
        CHECK(run.Seals() == 100);
    }
    SECTION("a member down at arrival is not credited")
    {
        auto* member = run.app.Runtime().Sessions().GetSession(0x200);
        REQUIRE(member != nullptr);
        helper.SetHp(0);
        run.Succeed();
        CHECK(run.Session().pendingCaravanResult);
        CHECK_FALSE(member->pendingCaravanResult);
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
