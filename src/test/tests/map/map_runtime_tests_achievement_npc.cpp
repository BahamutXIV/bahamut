#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "harness/test_application.h"
#include "harness/test_player.h"

#include "actor/achievement_category.h"
#include "actor/achievement_data.h"
#include "actor/character_persistence.h"
#include "common/db/fake_database.h"
#include "db/database.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "map_runtime.h"
#include "player_title_selection.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace
{

constexpr std::uint32_t kCharacterId   = 0x100;
constexpr std::uint32_t kButchersCrown = 8013401;
constexpr std::uint32_t kFillerItemId  = 4070001;

struct AchievementNpcRun
{
    AchievementNpcRun(std::uint32_t zone, const std::string& npcName, bahamut::map::CharacterPosition position, bool fullBag = false, std::uint8_t grandCompany = 0)
    : app(bahamut::test::ProductionMapStaticData())
    , player(app, kCharacterId)
    {
        bahamut::test::PlayerSpec spec;
        spec.zoneId         = zone;
        spec.position       = position;
        auto character      = bahamut::test::MakeTestCharacter(spec);
        character.gcCurrent = grandCompany;
        if (fullBag)
        {
            auto*      normal   = bahamut::map::FindCharacterItemPackage(character, bahamut::map::kCharacterItemPackageNormal);
            const auto capacity = bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageNormal).value();
            while (normal->items.size() < capacity)
            {
                normal->items.push_back({ 0, kFillerItemId, 1, 1 });
            }
        }
        app.RegisterCharacter(std::move(character));
        REQUIRE(player.Login().succeeded);
        REQUIRE(player.CompleteZoneIn().succeeded);
        app.Runtime().EnableAchievementLookup();
        npc = bahamut::test::ProductionScriptActorId(zone, npcName);
        REQUIRE(npc != 0);
    }

    bahamut::map::MapSession& Session()
    {
        auto* session = app.Runtime().Sessions().GetSession(kCharacterId);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session;
    }

    // One conversation, returning the ids of its earned notices.
    std::vector<std::uint32_t> Talk()
    {
        const auto started = player.StartEvent(npc, "talkDefault", 1);
        INFO(started.errorName);
        REQUIRE(started.succeeded);
        const auto finished = player.UpdateEvent();
        INFO(finished.errorName);
        REQUIRE(finished.succeeded);
        std::vector<std::uint32_t> earned;
        for (const auto* sends : { &started.clientSends, &finished.clientSends })
        {
            for (const auto& send : *sends)
            {
                if (send.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::AchievementEarned))
                {
                    REQUIRE(send.payload.size() >= 4);
                    earned.push_back(static_cast<std::uint32_t>(send.payload[0]) |
                                     static_cast<std::uint32_t>(send.payload[1]) << 8 |
                                     static_cast<std::uint32_t>(send.payload[2]) << 16 |
                                     static_cast<std::uint32_t>(send.payload[3]) << 24);
                }
            }
        }
        return earned;
    }

    std::size_t Held(std::uint32_t itemId)
    {
        const auto* normal = bahamut::map::FindCharacterItemPackage(*Session().character, bahamut::map::kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        return static_cast<std::size_t>(std::count_if(normal->items.begin(), normal->items.end(), [itemId](const auto& item)
                                                      {
                                                          return item.itemId == itemId;
                                                      }));
    }

    bool Selectable(std::uint32_t title)
    {
        return bahamut::map::SelectPlayerTitle(Session(), title).status == bahamut::map::PlayerTitleSelectionStatus::Applied;
    }

    bahamut::test::TestApplication app;
    bahamut::test::TestPlayer      player;
    std::uint32_t                  npc = 0;
};

bool RewardClaimed(std::uint32_t achievementId)
{
    auto row = bahamut::db::PreparedStmt(
        "SELECT reward_claimed_at FROM chara_achievements WHERE character_id = ? AND achievement_id = ?",
        kCharacterId,
        achievementId);
    REQUIRE(row);
    REQUIRE(row->Next());
    return !row->IsNull("reward_claimed_at");
}

// Marks each listed achievement as met.
void Meet(const std::vector<std::uint32_t>& achievementIds)
{
    std::vector<bahamut::map::AchievementProgressChange> changes;
    for (const auto id : achievementIds)
    {
        changes.push_back({ id, 1, 0, 1, false });
    }
    REQUIRE(bahamut::map::SaveCharacterAchievementProgress(kCharacterId, changes).save.Succeeded());
}

bool SendsCompletedOffset(std::uint32_t offset)
{
    const auto summary = bahamut::map::GetAchievementSummary(kCharacterId);
    REQUIRE(summary.Succeeded());
    const auto& offsets = summary.summary->completedPacketOffsets;
    return std::find(offsets.begin(), offsets.end(), offset) != offsets.end();
}

// Fails the title claim statement and passes every other one through.
class FailingTitleClaim final : public bahamut::db::Database
{
public:
    explicit FailingTitleClaim(bahamut::db::Database& production)
    : production_(production)
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (query == bahamut::map::kClaimAchievementTitleSql)
        {
            ++failures;
            bahamut::db::detail::SetLastErrorNumber(1064);
            return nullptr;
        }
        return production_.Execute(query, params);
    }

    std::string GetVersion() override
    {
        return production_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_.GetDriverVersion();
    }

    int failures = 0;

private:
    bahamut::db::Database& production_;
};

} // namespace

TEST_CASE("An achievement NPC unlocks its category, then pays each reward once", "[map][achievement][lua][database][map-runtime-achievement-npc]")
{
    const bool        fullBag = GENERATE(false, true);
    AchievementNpcRun run(130, "Atelloune", { 1110.000, 53.280, -447.400, 3.000 }, fullBag);
    const auto        points = run.Session().character->achievementPoints;
    // 107 holds an item reward, 101 none. Both were met while locked.
    const std::vector<bahamut::map::AchievementProgressChange> met{ { 101, 1, 0, 1, false }, { 107, 1, 0, 1, false } };
    const auto                                                 saved = bahamut::map::SaveCharacterAchievementProgress(kCharacterId, met);
    REQUIRE(saved.save.Succeeded());
    CHECK(saved.earnedIds.empty());
    CHECK(saved.points == points);

    CHECK(run.Talk() == std::vector<std::uint32_t>{ 100, 101, 107 });
    CHECK(run.Session().character->achievementPoints == points + 35);
    CHECK(run.Held(kButchersCrown) == 0);
    CHECK_FALSE(RewardClaimed(107));

    CHECK(run.Talk().empty());
    CHECK(run.Held(kButchersCrown) == (fullBag ? 0U : 1U));
    CHECK(RewardClaimed(107) == !fullBag);

    CHECK(run.Talk().empty());
    CHECK(run.Held(kButchersCrown) == (fullBag ? 0U : 1U));
    CHECK(run.Session().character->achievementPoints == points + 35);
}

TEST_CASE("An incomplete achievement offers no reward", "[map][achievement][lua][database][map-runtime-achievement-npc]")
{
    AchievementNpcRun                                          run(130, "Atelloune", { 1110.000, 53.280, -447.400, 3.000 });
    const std::vector<bahamut::map::AchievementProgressChange> short100k{ { 107, 1, 0, 100000, false } };
    REQUIRE(bahamut::map::SaveCharacterAchievementProgress(kCharacterId, short100k).save.Succeeded());
    CHECK(run.Talk() == std::vector<std::uint32_t>{ 100 });
    CHECK(run.Talk().empty());
    CHECK(run.Held(kButchersCrown) == 0);
}

TEST_CASE("Terremiaux completes a set worn during the talk", "[map][achievement][lua][database][map-runtime-achievement-npc]")
{
    AchievementNpcRun run(152, "Terremiaux", { -615.500, 4.030, -2461.400, 1.260 });
    auto&             worn = run.Session().character->activeEquipment.entries;
    for (const std::uint32_t itemId : { 8011709U, 8031719U, 8081209U })
    {
        worn.push_back({ 0, 0, itemId });
    }
    CHECK(run.Talk() == std::vector<std::uint32_t>{ 500 });
    run.Session().character->activeEquipment.entries.push_back({ 0, 0, 8090807U });
    CHECK(run.Talk() == std::vector<std::uint32_t>{ 501 });
    CHECK(run.Talk().empty());
}

TEST_CASE("The recent list holds only unlocked categories", "[map][achievement][database][map-runtime-achievement-npc]")
{
    AchievementNpcRun run(130, "Atelloune", { 1110.000, 53.280, -447.400, 3.000 });
    REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_achievements (character_id, achievement_id, completed_at) "
                                      "SELECT ?, achievement_id, 1 FROM achievement WHERE reward_points <> 0 "
                                      "AND achievement_id NOT IN (100, 200, 400, 500, 600, 700, 900, 1000, 1200, 1300, 1400, 1500)",
                                      kCharacterId));
    const auto latest = []
    {
        const auto summary = bahamut::map::GetAchievementSummary(kCharacterId);
        REQUIRE(summary.Succeeded());
        return summary.summary->latestAchievementIds;
    };
    CHECK(latest().empty());
    for (const auto category : bahamut::map::kAchievementCategoryIds)
    {
        CAPTURE(category);
        REQUIRE(bahamut::db::PreparedStmt(
            "INSERT INTO chara_achievements (character_id, achievement_id, completed_at) VALUES (?, ?, 1)",
            kCharacterId,
            category));
        const auto ids = latest();
        CHECK_FALSE(ids.empty());
        CHECK(std::all_of(ids.begin(), ids.end(), [category](const auto id)
                          {
                              return bahamut::map::AchievementCategory(id) == category;
                          }));
        REQUIRE(bahamut::db::PreparedStmt(
            "DELETE FROM chara_achievements WHERE character_id = ? AND achievement_id = ?",
            kCharacterId,
            category));
    }
}

TEST_CASE("An achievement title is collected at the NPC once", "[map][achievement][lua][database][map-runtime-achievement-npc]")
{
    AchievementNpcRun run(130, "Atelloune", { 1110.000, 53.280, -447.400, 3.000 });
    // Listed 106 has ordinal 6. Its parent 197 has ordinal 18 and holds title 200.
    Meet({ 106 });
    CHECK_FALSE(run.Selectable(200));

    CHECK(run.Talk() == std::vector<std::uint32_t>{ 100, 106 });
    const auto points = run.Session().character->achievementPoints;
    CHECK_FALSE(run.Selectable(200));
    CHECK(SendsCompletedOffset(6));
    CHECK_FALSE(SendsCompletedOffset(18));

    CHECK(run.Talk() == std::vector<std::uint32_t>{ 197 });
    CHECK(run.Session().character->achievementPoints == points);
    CHECK(run.Session().character->currentTitle == 0);
    CHECK(SendsCompletedOffset(18));
    CHECK(run.Selectable(200));

    CHECK(run.Talk().empty());
}

TEST_CASE("One talk pays one achievement reward in id order", "[map][achievement][lua][database][map-runtime-achievement-npc]")
{
    AchievementNpcRun run(130, "Atelloune", { 1110.000, 53.280, -447.400, 3.000 });
    Meet({ 106, 107 });
    CHECK(run.Talk() == std::vector<std::uint32_t>{ 100, 106, 107 });

    CHECK(run.Talk() == std::vector<std::uint32_t>{ 197 });
    CHECK(run.Held(kButchersCrown) == 0);

    CHECK(run.Talk().empty());
    CHECK(run.Held(kButchersCrown) == 1);
}

TEST_CASE("A full bag does not block a pending achievement title", "[map][achievement][lua][database][map-runtime-achievement-npc]")
{
    AchievementNpcRun run(130, "Atelloune", { 1110.000, 53.280, -447.400, 3.000 }, true);
    // 107 holds an item. 115 holds title 201 on parent 198.
    Meet({ 107, 115 });
    CHECK(run.Talk() == std::vector<std::uint32_t>{ 100, 107, 115 });

    CHECK(run.Talk() == std::vector<std::uint32_t>{ 198 });
    CHECK(run.Selectable(201));
    CHECK_FALSE(RewardClaimed(107));

    CHECK(run.Talk().empty());
    CHECK_FALSE(RewardClaimed(107));
    CHECK(run.Held(kButchersCrown) == 0);
}

TEST_CASE("A listed achievement without its own title link pays its parent title", "[map][achievement][lua][database][map-runtime-achievement-npc]")
{
    AchievementNpcRun run(170, "Alamenain", { 249.500, 248.550, -1025.300, 0.100 });
    Meet({ 905 });
    CHECK(run.Talk() == std::vector<std::uint32_t>{ 900, 905 });
    CHECK_FALSE(run.Selectable(700));
    CHECK(run.Talk() == std::vector<std::uint32_t>{ 997 });
    CHECK(run.Selectable(700));
}

TEST_CASE("A failed achievement title save leaves the title claimable", "[map][achievement][lua][database][map-runtime-achievement-npc]")
{
    AchievementNpcRun run(130, "Atelloune", { 1110.000, 53.280, -447.400, 3.000 });
    Meet({ 106 });
    CHECK(run.Talk() == std::vector<std::uint32_t>{ 100, 106 });
    {
        FailingTitleClaim                                 failing(bahamut::db::GetDatabase());
        const bahamut::db::testing::ScopedDatabaseInstall install{ &failing };
        CHECK(run.Talk().empty());
        CHECK(failing.failures == 1);
    }
    CHECK_FALSE(run.Selectable(200));
    CHECK(run.Talk() == std::vector<std::uint32_t>{ 197 });
    CHECK(run.Selectable(200));
}

TEST_CASE("Grand Company titles are paid only by the player's company NPC", "[map][achievement][lua][database][map-runtime-achievement-npc]")
{
    const bool        own = GENERATE(false, true);
    AchievementNpcRun run(232, "Storm_Rhof", { 169.200, 0.000, -182.200, -1.500 }, false, static_cast<std::uint8_t>(own ? 1 : 2));
    // Listed 1506 has parent 1671 and title 1000.
    Meet({ 1506 });
    const auto unlocked = run.Talk();
    CHECK(std::count(unlocked.begin(), unlocked.end(), 1500U) == (own ? 1 : 0));
    CHECK(run.Talk() == (own ? std::vector<std::uint32_t>{ 1671 } : std::vector<std::uint32_t>{}));
    CHECK(run.Selectable(1000) == own);
}
