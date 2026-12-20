#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <vector>

#include "map/fishing/fishing_data.h"
#include "map/gathering/pool_quest_gate.h"
#include "map/lua/fishing_catalog.h"
#include "map/lua/gathering_catalog.h"

TEST_CASE("Lua gathering catalog indexes its three typed tables", "[map][lua][gathering][gathering-fishing-catalog]")
{
    using namespace bahamut::map;
    using namespace bahamut::map::gathering;
    GatheringPoint point;
    point.id            = 1;
    point.zoneId        = 100;
    point.placeId       = 200;
    point.gatheringType = "mining";
    point.classId       = bahamut::ClassId::Min;
    point.commandId     = 22002;
    point.actorClassId  = 1200052;
    point.itemPoolId    = 9001;
    LandGatheringPool      pool{ 9001, 200, 22002, "mining", 1, "Test Pool" };
    LandGatheringPoolEntry entry{ 9001, 1001, "Ore", 5, 1, 2, -4 };
    GatheringCatalog       catalog({ point }, { pool }, { entry });

    CHECK(catalog.Points().size() == 1);
    CHECK(catalog.Pools().size() == 1);
    CHECK(catalog.Entries().size() == 1);
    const auto* found = catalog.PointById(1);
    REQUIRE(found != nullptr);
    CHECK(found->gatheringType == "mining");
    CHECK(found->commandId == 22002);
    CHECK(catalog.IsPointUsable(*found));
    REQUIRE(catalog.EntriesForPool(9001).size() == 1);
    CHECK(catalog.EntriesForPool(9001).front().sweetSpot == -4);
}

TEST_CASE("Lua gathering usability resolves fish pools in their own ID namespace", "[map][lua][gathering][gathering-fishing-catalog]")
{
    using namespace bahamut::map;
    using namespace bahamut::map::gathering;
    GatheringPoint point;
    point.id            = 8;
    point.zoneId        = 100;
    point.placeId       = 200;
    point.gatheringType = "spearfishing";
    point.classId       = kClassFisher;
    point.commandId     = kCommandSpearfish;
    point.actorClassId  = kActorSpearfish;
    point.itemPoolId    = 9001;
    LandGatheringPool collidingLandPool{
        9001, 200, kCommandQuarry, "quarrying", 1, "collision"
    };
    LandGatheringPoolEntry landEntry{ 9001, 1001, "ore", 1, 1, 1, std::nullopt };
    GatheringCatalog       gatheringCatalog({ point }, { collidingLandPool }, { landEntry });

    fishing::FishingPool      spearPool{ 9001, 200, "spearfishing", 1, "river", "spear" };
    fishing::FishingPoolEntry spearEntry{ 9001, 2001, 1, 0, 10, std::nullopt, 1, 1 };
    fishing::FishingArea      spearArea{
        1, 100, 200, "Test River", 1, 1, 0.0F, 0.0F, 0, 9001, "river"
    };
    FishingCatalog fishingCatalog({ spearPool }, { spearEntry }, { spearArea }, {});

    CHECK_FALSE(gatheringCatalog.IsPointUsable(point));
    CHECK(gatheringCatalog.IsPointUsable(point, fishingCatalog));
    CHECK(gatheringCatalog.UsablePoints(fishingCatalog).size() == 1);

    FishingCatalog missingAreaCatalog({ spearPool }, { spearEntry }, {}, {});
    CHECK_FALSE(gatheringCatalog.IsPointUsable(point, missingAreaCatalog));
}

TEST_CASE("Lua gathering usability rejects land points mismatched to their pool", "[map][lua][gathering][gathering-fishing-catalog]")
{
    using namespace bahamut::map;
    using namespace bahamut::map::gathering;
    GatheringPoint point;
    point.id            = 9;
    point.zoneId        = 100;
    point.placeId       = 200;
    point.gatheringType = "mining";
    point.classId       = kClassMiner;
    point.commandId     = kCommandMine;
    point.actorClassId  = kActorMine;
    point.itemPoolId    = 9002;
    LandGatheringPool      pool{ 9002, 201, kCommandQuarry, "quarrying", 1, "wrong" };
    LandGatheringPoolEntry entry{ 9002, 1001, "ore", 1, 1, 1, std::nullopt };
    GatheringCatalog       catalog({ point }, { pool }, { entry });

    CHECK_FALSE(catalog.IsPointUsable(point));
    CHECK(catalog.UsablePoints().empty());

    pool.placeId       = point.placeId;
    pool.actionCommand = static_cast<std::uint16_t>(point.commandId);
    pool.gatheringType = point.gatheringType;
    entry.weight       = 0;
    GatheringCatalog emptyCatalog({ point }, { pool }, { entry });
    CHECK_FALSE(emptyCatalog.IsPointUsable(point));
}

TEST_CASE("Lua fishing catalog indexes its four tables and resolves a usable area", "[map][lua][fishing][gathering-fishing-catalog]")
{
    using namespace bahamut::map;
    fishing::FishingPool      pool{ 9101, 200, "fishing", 1, "river", "Rod Pool" };
    fishing::FishingPoolEntry entry{ 9101, 2001, 4, 0, 10, std::int8_t(-3), 5, 1 };
    fishing::FishingArea      area{ 1, 100, 200, "Test River", 1, 1, 5.0F, 6.0F, 9101, 0, "river" };
    fishing::FishingBaitRule  bait{ 55, "river", 9101, 0.1, 1.25, 0.05 };
    FishingCatalog            catalog({ pool }, { entry }, { area }, { bait });

    CHECK(catalog.Pools().size() == 1);
    CHECK(catalog.Entries().size() == 1);
    CHECK(catalog.Areas().size() == 1);
    CHECK(catalog.BaitRules().size() == 1);
    const auto* found = catalog.AreaById(1);
    REQUIRE(found != nullptr);
    CHECK(catalog.IsAreaUsable(*found, fishing::FishingMode::Rod));
    CHECK_FALSE(catalog.IsAreaUsable(*found, fishing::FishingMode::Spearfishing));
    const auto* rule = catalog.BaitRuleFor(55, "river", 9101);
    REQUIRE(rule != nullptr);
    CHECK(rule->biteBonus == 0.1);
    CHECK(catalog.EntriesForPool(9101).front().sweetSpot == -3);
}

TEST_CASE("Lua fishing usability enforces area pool place and water compatibility", "[map][lua][fishing][gathering-fishing-catalog]")
{
    using namespace bahamut::map;
    fishing::FishingPool      pool{ 1, 20, "fishing", 1, "river", "rod" };
    fishing::FishingPoolEntry entry{ 1, 100, 2, 0, 10, std::nullopt, 1, 1 };
    fishing::FishingArea      matching{ 3, 4, 20, "Test River", 1, 1, 5.0F, 6.0F, 1, 0, "river" };
    fishing::FishingArea      wrongPlace = matching;
    wrongPlace.placeId                   = 21;
    fishing::FishingArea wrongWater      = matching;
    wrongWater.waterType                 = "lake";
    FishingCatalog catalog({ pool }, { entry }, { matching, wrongPlace, wrongWater }, {});

    CHECK(catalog.IsAreaUsable(matching, fishing::FishingMode::Rod));
    CHECK_FALSE(catalog.IsAreaUsable(wrongPlace, fishing::FishingMode::Rod));
    CHECK_FALSE(catalog.IsAreaUsable(wrongWater, fishing::FishingMode::Rod));

    entry.weight = 0;
    FishingCatalog emptyCatalog({ pool }, { entry }, { matching }, {});
    CHECK_FALSE(emptyCatalog.IsAreaUsable(matching, fishing::FishingMode::Rod));
}

TEST_CASE("Gathering and fishing quest-only pool rows open at their quest phase", "[map][lua][gathering][fishing][gathering-fishing-catalog]")
{
    std::vector<bahamut::map::CharacterScenarioQuest> quests;
    CHECK(bahamut::map::IsPoolQuestGateOpen(quests, std::nullopt, 0));
    CHECK_FALSE(bahamut::map::IsPoolQuestGateOpen(quests, 110460U, 0));

    bahamut::map::CharacterScenarioQuest minerQuest;
    minerQuest.questId      = 110460;
    minerQuest.currentPhase = 5;
    quests.push_back(minerQuest);
    CHECK(bahamut::map::IsPoolQuestGateOpen(quests, 110460U, 0));
    CHECK_FALSE(bahamut::map::IsPoolQuestGateOpen(quests, 110460U, 7));
    CHECK_FALSE(bahamut::map::IsPoolQuestGateOpen(quests, 110500U, 1));

    quests.front().currentPhase = 7;
    CHECK(bahamut::map::IsPoolQuestGateOpen(quests, 110460U, 7));
}
