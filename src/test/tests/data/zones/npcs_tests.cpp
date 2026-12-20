#include <catch2/catch_test_macros.hpp>

#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actor_spawn.h"
#include "harness/test_application.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{

struct ExpectedCity
{
    std::uint32_t                     zoneId;
    std::string_view                  zoneName;
    std::span<const std::string_view> uniqueIds;
};

struct ExpectedTargetableNpc
{
    std::uint32_t    zoneId;
    std::string_view uniqueId;
    std::uint32_t    actorClassId;
    std::uint32_t    displayNameId;
};

const bahamut::map::ScriptActorSpawnDefinition* FindActor(
    std::span<const bahamut::map::ScriptActorSpawnDefinition> actors,
    std::string_view                                          uniqueId)
{
    for (const bahamut::map::ScriptActorSpawnDefinition& actor : actors)
    {
        if (actor.uniqueId == uniqueId)
        {
            return &actor;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("Production starter city NPC actor spawns match pinned ids and appearances", "[map][database][data][npcs]")
{
    static constexpr std::array<std::string_view, 17> limsaActors = {
        "Well_Traveled_Merchant", "Tipsy_Adventurer", "Cultivated_Tender", "Anxious_Adventurer", "Baby_Faced_Adventurer", "Austere_Adventurer", "Undignified_Adventurer", "Shadowy_Traveler", "Astute_Merchant", "Voluptuous_Vixen", "Indifferent_Passerby", "Prattling_Adventurer", "Lanky_Traveler", "Grinning_Adventurer", "Rostnsthal", "Exit_Door", "Opening_Jelly"
    };
    static constexpr std::array<std::string_view, 3> gridaniaActors = {
        "Yda", "Papalymo", "Openingstoper_Gridania"
    };
    static constexpr std::array<std::string_view, 26> uldahActors = {
        "Ascilia", "Warburton", "Stocky_Stranger", "Rururaji", "Big_Bellied_Barker", "Fretful_Farmhand", "Debauched_Demoness", "Dapper_Dan", "Loutish_Lad", "Gil_Digging_Mistress", "Twittering_Tomboy", "Exit_Trigger", "Door1", "Door2", "Opening_Stoper_Uldah", "Door3", "Man0u0_Crowd_Hyur_M", "Man0u0_Crowd_Hyur_F", "Man0u0_Crowd_Elezen_M", "Man0u0_Crowd_Elezen_F", "Man0u0_Crowd_Lalafell_M", "Man0u0_Crowd_Lalafell_F", "Man0u0_Crowd_Miqote", "Man0u0_Crowd_Roegadyn", "Man0u0_Tutorial_Mapobj1", "Man0u0_Tutrl_Gate"
    };
    static constexpr std::array<ExpectedCity, 3> cities = {
        ExpectedCity{ 193, "ocn0Battle02", limsaActors },
        ExpectedCity{ 166, "fst0Battle03", gridaniaActors },
        ExpectedCity{ 184, "wil0Battle01", uldahActors }
    };

    for (const ExpectedCity& city : cities)
    {
        const std::vector<bahamut::map::ScriptActorSpawnDefinition> actors =
            bahamut::test::ProductionActorSpawnDefinitions(city.zoneId);
        REQUIRE(actors.size() == city.uniqueIds.size());

        std::set<std::string>   uniqueIds;
        std::set<std::uint32_t> actorIds;
        for (std::size_t index = 0; index < actors.size(); ++index)
        {
            const bahamut::map::ScriptActorSpawnDefinition& actor = actors[index];
            CAPTURE(city.zoneId, index, actor.uniqueId);
            CHECK(actor.uniqueId == city.uniqueIds[index]);
            CHECK(actor.zoneId == city.zoneId);
            CHECK(actor.zoneName == city.zoneName);
            CHECK(actor.actorNumber == index + 2);
            CHECK(actor.actorId == bahamut::map::MakeNpcActorId(
                                       city.zoneId,
                                       static_cast<std::uint32_t>(index + 2)));
            CHECK(actor.classPath.find("/Chara/") == std::string::npos);
            CHECK(actor.className.find("Crowd") == std::string::npos);
            CHECK(actor.className.find("Retainer") == std::string::npos);
            CHECK(uniqueIds.insert(actor.uniqueId).second);
            CHECK(actorIds.insert(actor.actorId).second);
            if (actor.mapObjectProperties.has_value() || actor.className == "DoorStandard")
            {
                CHECK(city.zoneId == 184);
                CHECK(actor.className == "DoorStandard");
                CHECK(actor.mapObjectProperties.has_value());
            }
        }
    }

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> gridania =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    const bahamut::map::ScriptActorSpawnDefinition* yda      = FindActor(gridania, "Yda");
    const bahamut::map::ScriptActorSpawnDefinition* papalymo = FindActor(gridania, "Papalymo");
    REQUIRE(yda != nullptr);
    REQUIRE(papalymo != nullptr);
    using Slot = bahamut::map::CharacterAppearanceSlot;
    CHECK(yda->appearance.modelId == 2);
    CHECK(yda->appearance.GetId(Slot::BodyGear) == 10532);
    CHECK(yda->appearance.GetId(Slot::LegsGear) == 1664);
    CHECK(yda->appearance.GetId(Slot::MainHand) == 58723339);
    CHECK(papalymo->appearance.modelId == 5);
    CHECK(papalymo->appearance.GetId(Slot::BodyGear) == 7589);
    CHECK(papalymo->appearance.GetId(Slot::LegsGear) == 16641);
    CHECK(papalymo->appearance.GetId(Slot::MainHand) == 310379590);

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> uldah =
        bahamut::test::ProductionActorSpawnDefinitions(184);
    const std::array<std::pair<std::string_view, std::uint32_t>, 3> doors = {
        std::pair{ "Door1", 2829U },
        std::pair{ "Door2", 2825U },
        std::pair{ "Door3", 4040U }
    };
    for (const auto& [uniqueId, instance] : doors)
    {
        const bahamut::map::ScriptActorSpawnDefinition* door = FindActor(uldah, uniqueId);
        REQUIRE(door != nullptr);
        REQUIRE(door->mapObjectProperties.has_value());
        CHECK(door->mapObjectProperties->layout == 0x1A5);
        CHECK(door->mapObjectProperties->instance == instance);
    }

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> coerthas =
        bahamut::test::ProductionActorSpawnDefinitions(143);
    const bahamut::map::ScriptActorSpawnDefinition* controller =
        FindActor(coerthas, "Dalamud_Controller_Coerthas");
    REQUIRE(controller != nullptr);
    CHECK(controller->actorClassId == 5900040);
    CHECK(controller->appearance.modelId == 2);

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> limsa =
        bahamut::test::ProductionActorSpawnDefinitions(193);
    CHECK(FindActor(limsa, "Opening_Yshtola") == nullptr);
    CHECK(FindActor(limsa, "Opening_Stahlmann") == nullptr);

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> uldahCrypt =
        bahamut::test::ProductionActorSpawnDefinitions(209);
    const auto* cryptGate = FindActor(uldahCrypt, "Man2u0_Crypt_Gate");
    REQUIRE(cryptGate != nullptr);
    CHECK(cryptGate->actorClassId == 5900003);
    CHECK(cryptGate->privateAreaName == "PrivateAreaMasterPast");
    CHECK(cryptGate->privateAreaLevel == 7);
    REQUIRE(cryptGate->mapObjectProperties.has_value());
    CHECK(cryptGate->mapObjectProperties->layout == 421);
    CHECK(cryptGate->mapObjectProperties->instance == 2824);

    const std::array<ExpectedTargetableNpc, 5> targetableNpcs = {
        ExpectedTargetableNpc{ 129, "Storm_Sergeant_Larille", 1500284, 1300166 },
        ExpectedTargetableNpc{ 129, "Randwulf", 1500287, 1000200 },
        ExpectedTargetableNpc{ 130, "Storm_Friont", 1500213, 1300165 },
        ExpectedTargetableNpc{ 133, "Storm_Private_Holt", 1500339, 1000252 },
        ExpectedTargetableNpc{ 209, "Flame_Private_Yar", 1500338, 1100443 }
    };
    for (const ExpectedTargetableNpc& expected : targetableNpcs)
    {
        const std::vector<bahamut::map::ScriptActorSpawnDefinition> actors =
            bahamut::test::ProductionActorSpawnDefinitions(expected.zoneId);
        const bahamut::map::ScriptActorSpawnDefinition* actor =
            FindActor(actors, expected.uniqueId);
        REQUIRE(actor != nullptr);
        CHECK(actor->actorClassId == expected.actorClassId);
        CHECK(actor->displayNameId == expected.displayNameId);
        CHECK(actor->propertyFlags == 19);
        REQUIRE(actor->eventConditions.has_value());
        const auto& talks = actor->eventConditions->talkEventConditions;
        REQUIRE(talks.size() == 1);
        CHECK(talks.front().conditionName == "talkDefault");
        CHECK(talks.front().priority == 4);
        CHECK(talks.front().nonBlocking == 0);

        const auto plan = bahamut::map::BuildScriptActorSpawnAndInitPlan(*actor);
        REQUIRE(plan.Succeeded());
        CHECK(std::any_of(plan.entries.begin(), plan.entries.end(), [](const auto& entry)
                          {
                              return entry.kind == bahamut::map::ScriptActorSpawnEntryKind::ActorEventConditionPacket;
                          }));
        CHECK(std::any_of(plan.entries.begin(), plan.entries.end(), [](const auto& entry)
                          {
                              return entry.kind == bahamut::map::ScriptActorSpawnEntryKind::ActorEventStatusPacket;
                          }));
    }
}
