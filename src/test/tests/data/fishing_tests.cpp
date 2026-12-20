#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "data/datasets/fishing/dataset.h"
#include "data/loader.h"
#include "lua/fishing_catalog.h"
#include "yaml_parser.h"

#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace
{

using bahamut::map::data::fishing_catalog::Dataset;

constexpr std::string_view kPool = R"(  - {id: 10051, place_id: 1005, gathering_type: "fishing", grade: 1, water_type: "neutral", label: "Bearded Rock"})";
constexpr std::string_view kItem = R"(  - {pool_id: 10051, item_id: 3011205, weight: 100, min_depth: 7, max_depth: 7, sweet_spot: 2, difficulty: 10, min_rank: 1})";
constexpr std::string_view kBait = R"(  - {item_id: 3940001, water_type: "neutral", pool_id: 0, bite_bonus: 0, weight_multiplier: 1, lure_loss_chance: 0})";
constexpr std::string_view kArea = R"(  - {id: 1, place_id: 1005, place_name: "Bearded Rock", region: 1, grade: 1, anchor_x: 29.970, anchor_z: -35.470, zone_id: 128, fishing_pool_id: 10051, spearfishing_pool_id: 10052, water_type: "neutral"})";

std::string Document(std::string_view pools = kPool, std::string_view items = kItem, std::string_view bait = kBait, std::string_view areas = kArea)
{
    std::string text;
    for (const auto& [key, rows] : { std::pair{ "pools:\n", pools }, std::pair{ "pool_items:\n", items }, std::pair{ "bait_rules:\n", bait }, std::pair{ "areas:\n", areas } })
    {
        text += key;
        text += rows;
        text += "\n";
    }
    return text;
}

std::string Replace(std::string text, std::string_view from, std::string_view to)
{
    const auto at = text.find(from);
    REQUIRE(at != std::string::npos);
    text.replace(at, from.size(), to);
    return text;
}

std::string Twice(std::string_view row)
{
    return std::string(row) + "\n" + std::string(row);
}

} // namespace

TEST_CASE("Fishing catalog decodes every production row", "[map][data][fishing]")
{
    const std::string text    = bahamut::map::data::ReadFile("data/fishing.yaml");
    const auto        records = Dataset::Decode(text);
    REQUIRE(records.pools.size() == 44);
    REQUIRE(records.entries.size() == 237);
    REQUIRE(records.baitRules.size() == 22);
    REQUIRE(records.areas.size() == 60);

    const auto root = bahamut::yaml::Read(text);
    for (std::size_t index = 0; index < records.pools.size(); ++index)
    {
        const auto& row      = root["pools"][index];
        const auto& expected = records.pools[index];
        CAPTURE(index);
        CHECK(expected.id == row["id"].as<std::uint32_t>());
        CHECK(expected.placeId == row["place_id"].as<std::uint32_t>());
        CHECK(expected.gatheringType == row["gathering_type"].as<std::string>());
        CHECK(expected.grade == row["grade"].as<unsigned>());
        CHECK(expected.waterType == row["water_type"].as<std::string>());
        CHECK(expected.label == row["label"].as<std::string>());
    }
    std::size_t questGated = 0;
    for (std::size_t index = 0; index < records.entries.size(); ++index)
    {
        const auto& row      = root["pool_items"][index];
        const auto& expected = records.entries[index];
        CAPTURE(index);
        CHECK(expected.poolId == row["pool_id"].as<std::uint32_t>());
        CHECK(expected.itemId == row["item_id"].as<std::uint32_t>());
        CHECK(expected.weight == row["weight"].as<int>());
        CHECK(expected.minDepth == row["min_depth"].as<unsigned>());
        CHECK(expected.maxDepth == row["max_depth"].as<unsigned>());
        CHECK(expected.difficulty == row["difficulty"].as<unsigned>());
        CHECK(expected.minRank == row["min_rank"].as<unsigned>());
        CHECK(expected.sweetSpot.has_value() == static_cast<bool>(row["sweet_spot"]));
        if (row["sweet_spot"])
        {
            CHECK(expected.sweetSpot == row["sweet_spot"].as<int>());
        }
        CHECK(expected.requiredQuestId.has_value() == static_cast<bool>(row["required_quest_id"]));
        if (row["required_quest_id"])
        {
            ++questGated;
            CHECK(expected.requiredQuestId == 110500U);
            CHECK(expected.minPhase == 1U);
        }
        else
        {
            CHECK(expected.minPhase == 0U);
        }
    }
    CHECK(questGated == 3);
    CHECK(records.entries.front().itemId == 3011205U);
    for (std::size_t index = 0; index < records.areas.size(); ++index)
    {
        const auto& row      = root["areas"][index];
        const auto& expected = records.areas[index];
        CAPTURE(index);
        CHECK(expected.id == index + 1);
        CHECK(expected.zoneId == row["zone_id"].as<std::uint32_t>());
        CHECK(expected.placeId == row["place_id"].as<std::uint32_t>());
        CHECK(expected.placeName == row["place_name"].as<std::string>());
        CHECK(expected.region == row["region"].as<unsigned>());
        CHECK(expected.grade == row["grade"].as<unsigned>());
        CHECK(std::bit_cast<std::uint32_t>(expected.anchorX) == std::bit_cast<std::uint32_t>(static_cast<float>(row["anchor_x"].as<double>())));
        CHECK(std::bit_cast<std::uint32_t>(expected.anchorZ) == std::bit_cast<std::uint32_t>(static_cast<float>(row["anchor_z"].as<double>())));
        CHECK(expected.fishingPoolId == row["fishing_pool_id"].as<std::uint32_t>());
        CHECK(expected.spearfishingPoolId == row["spearfishing_pool_id"].as<std::uint32_t>());
        CHECK(expected.waterType == row["water_type"].as<std::string>());
    }
    for (std::size_t index = 0; index < records.baitRules.size(); ++index)
    {
        const auto& row      = root["bait_rules"][index];
        const auto& expected = records.baitRules[index];
        CAPTURE(index);
        CHECK(expected.itemId == row["item_id"].as<std::uint32_t>());
        CHECK(expected.waterType == row["water_type"].as<std::string>());
        CHECK(expected.poolId == row["pool_id"].as<std::uint32_t>());
        CHECK(expected.biteBonus == row["bite_bonus"].as<double>());
        CHECK(expected.weightMultiplier == row["weight_multiplier"].as<double>());
        CHECK(expected.lureLossChance == row["lure_loss_chance"].as<double>());
    }
    CHECK(records.baitRules.front().lureLossChance == 0.0);
    CHECK(records.baitRules.back().lureLossChance == 0.10);
}

TEST_CASE("Fishing catalog rejects invalid authoring", "[map][data][fishing]")
{
    struct Case
    {
        std::string text;
        const char* fragment;
    };

    const std::string spare   = Replace(std::string(kArea), "zone_id: 128", "zone_id: 129");
    const std::string upper   = Replace(std::string(kBait), "\"neutral\"", "\"NEUTRAL\"");
    const std::string noArea  = Document().substr(0, Document().find("areas:"));
    const Case        cases[] = {
        { Replace(Document(), "grade: 1, water_type", "grade: 0, water_type"), "pools[1].grade" },
        { Replace(Document(), "{id: 10051, place_id", "{id: 0, place_id"), "pools[1].id" },
        { Replace(Document(), "{id: 10051, place_id", "{id: 10051, id: 1, place_id"), "duplicate YAML key: id" },
        { Replace(Document(), std::string(kPool), "  - 5"), "pools[1] must be a record" },
        { Replace(Document(), "max_depth: 7", "max_depth: 11"), "pool_items[1].max_depth" },
        { Replace(Document(), "min_depth: 7", "min_depth: 8"), "pool_items[1].max_depth" },
        { Replace(Document(), "sweet_spot: 2", "sweet_spot: 6"), "pool_items[1].sweet_spot" },
        { Replace(Document(), "weight: 100", "weight: 1.5"), "pool_items[1].weight" },
        { Replace(Document(), "weight: 100", "weight: many"), "pool_items[1].weight" },
        { Replace(Document(), "weight: 100", "weight: \"100\""), "pool_items[1].weight" },
        { Replace(Document(), "grade: 1, water_type: \"neutral\"", "grade: 1, water_type: true"), "pools[1].water_type" },
        { Replace(Document(), "difficulty: 10, ", ""), "pool_items[1].difficulty" },
        { Replace(Document(), "min_rank: 1}", "min_rank: 1, bogus: 1}"), "unknown YAML field: bogus" },
        { Replace(Document(), "min_rank: 1}", "min_rank: 1, min_phase: 1}"), "pool_items[1].required_quest_id" },
        { Replace(Document(), "min_rank: 1}", "min_rank: 1, required_quest_id: \"quest\"}"), "pool_items[1].required_quest_id" },
        { Replace(Document(), "weight_multiplier: 1", "weight_multiplier: 0"), "bait_rules[1].weight_multiplier" },
        { Replace(Document(), "bite_bonus: 0", "bite_bonus: .inf"), "bait_rules[1].bite_bonus" },
        { Replace(Document(), "lure_loss_chance: 0}", "lure_loss_chance: 2}"), "bait_rules[1].lure_loss_chance" },
        { Replace(Document(), "region: 1, grade: 1", "region: 1, grade: 0"), "areas[1].grade" },
        { Replace(Document(), "anchor_x: 29.970", "anchor_x: .nan"), "areas[1].anchor_x" },
        { Replace(Document(), "areas:", "areaz:"), "unknown YAML field: areaz" },
        { noArea, "areas must be a sequence" },
        { Document(Twice(kPool)), "pools[2].id duplicates" },
        { Document(kPool, Twice(kItem)), "pool_items[2].pool_id,item_id duplicates" },
        { Document(kPool, kItem, Twice(kBait)), "bait_rules[2].item_id,water_type,pool_id duplicates" },
        { Document(kPool, kItem, std::string(kBait) + "\n" + upper), "bait_rules[2].item_id,water_type,pool_id duplicates" },
        { Document(kPool, kItem, kBait, Twice(kArea)), "areas[2].zone_id,place_id duplicates" },
        { Document(kPool, kItem, kBait, std::string(kArea) + "\n" + spare), "areas[2].id duplicates a primary key" },
    };
    for (const auto& item : cases)
    {
        INFO(item.text);
        CHECK_THROWS_WITH(Dataset::Decode(item.text), Catch::Matchers::ContainsSubstring(item.fragment));
    }
}

TEST_CASE("Fishing catalog keeps optional columns and normalizes keys", "[map][data][fishing]")
{
    std::string text   = Replace(Document(), "sweet_spot: 2", "sweet_spot: 0");
    text               = Replace(text, "min_rank: 1}", "min_rank: 1, required_quest_id: 110500, min_phase: 1}");
    text               = Replace(text, "fishing_pool_id: 10051, spearfishing_pool_id: 10052", "fishing_pool_id: 0, spearfishing_pool_id: 0");
    text               = Replace(text, "water_type: \"neutral\", pool_id: 0", "water_type: \"NEUTRAL\", pool_id: 0");
    const auto records = Dataset::Decode(text);
    REQUIRE(records.entries.size() == 1);
    CHECK(records.entries.front().sweetSpot == 0);
    CHECK(records.entries.front().requiredQuestId == 110500U);
    CHECK(records.entries.front().minPhase == 1U);
    CHECK(records.baitRules.front().waterType == "neutral");
    CHECK(records.areas.front().anchorX == 29.97F);
    CHECK(records.areas.front().anchorZ == -35.47F);

    const bahamut::map::FishingCatalog catalog(records.pools, records.entries, records.areas, records.baitRules);
    CHECK_FALSE(catalog.IsAreaUsable(catalog.Areas().front(), bahamut::map::fishing::FishingMode::Rod));

    const auto plain = Dataset::Decode(Document());
    REQUIRE(plain.entries.size() == 1);
    CHECK(plain.entries.front().sweetSpot == 2);
    CHECK_FALSE(plain.entries.front().requiredQuestId.has_value());

    const auto empty = Dataset::Decode("pools: []\npool_items: []\nbait_rules: []\nareas: []\n");
    CHECK(empty.pools.empty());
    CHECK(empty.areas.empty());
}

TEST_CASE("Fishing catalog loader prefixes the path", "[map][data][fishing]")
{
    const auto records = bahamut::map::data::LoadFishingCatalog();
    CHECK(records.pools.size() == 44);
    CHECK_THROWS_WITH(bahamut::map::data::LoadFishingCatalog("data/missing-fishing.yaml"), Catch::Matchers::StartsWith("data/missing-fishing.yaml: "));
}
