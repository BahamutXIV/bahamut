#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "data/datasets/gathering/dataset.h"
#include "data/loader.h"
#include "lua/activity_catalog.h"
#include "lua/gathering_catalog.h"
#include "yaml_parser.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace
{

using bahamut::map::data::gathering_catalog::Dataset;

constexpr std::string_view kPolicy = R"(policy: {normal_group_limit: 48, normal_spacing: 20, normal_reuse_distinct_minimum: 2, exclude_just_depleted: true, truth_candidate_limit: 48, truth_miner_spacing: 20, truth_selection_bucket_seconds: 600, truth_reveal_lease_seconds: 600})";
constexpr std::string_view kPool   = R"(  - {id: 10051, place_id: 1005, action_command: 22002, gathering_type: "mining", min_level: 0, label: "Bearded Rock mining"})";
constexpr std::string_view kItem   = R"(  - {pool_id: 10051, item_id: 10001001, item_name: "Tin Ore", weight: 100, min_quantity: 1, max_quantity: 1, sweet_spot: 1})";
constexpr std::string_view kPoint  = R"(  - {id: 1, place_id: 2012, place_name: "Bentbranch", gathering_type: "quarrying", class_id: 39, command_id: 22006, grade: 1, min_level: 0, pos_x: 399.871, pos_y: 0.682, pos_z: -446.855, rot: 0.726, zone_id: 150, radius: 4.0, actor_class_id: 1200053, item_pool_id: 20122, label: "mining", hidden: false, requires_truth: false})";

std::string Document(std::string_view policy = kPolicy, std::string_view pools = kPool, std::string_view items = kItem, std::string_view points = kPoint)
{
    std::string text = std::string(policy) + "\n";
    for (const auto& [key, rows] : { std::pair{ "pools:\n", pools }, std::pair{ "pool_items:\n", items }, std::pair{ "points:\n", points } })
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

std::uint32_t Bits(const float value)
{
    return std::bit_cast<std::uint32_t>(value);
}

std::uint32_t RowBits(const bahamut::yaml::Node& row, const char* key)
{
    return Bits(static_cast<float>(row[key].as<double>()));
}

// Writes one catalog file under the system temp directory and removes it.
class TempCatalog
{
public:
    explicit TempCatalog(std::string_view text)
    {
        // Random part keeps concurrent test shards apart.
        static std::uint64_t sequence{};
        const auto           nonce = (static_cast<std::uint64_t>(std::random_device{}()) << 32) | std::random_device{}();
        path                       = std::filesystem::temp_directory_path() / ("bahamut-gathering-" + std::to_string(nonce) + '-' + std::to_string(sequence++) + ".yaml");
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        REQUIRE(output);
    }

    ~TempCatalog()
    {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

    TempCatalog(const TempCatalog&)            = delete;
    TempCatalog& operator=(const TempCatalog&) = delete;

    std::filesystem::path path;
};

} // namespace

TEST_CASE("Gathering catalog decodes every production row", "[map][data][gathering]")
{
    constexpr std::size_t kPublicPointCount = 3321;
    const std::string     text              = bahamut::map::data::ReadFile("data/gathering.yaml");
    const auto            records           = Dataset::Decode(text);
    REQUIRE(records.points.size() == kPublicPointCount + 20);
    REQUIRE(records.pools.size() == 70);
    REQUIRE(records.entries.size() == 306);

    const auto  root   = bahamut::yaml::Read(text);
    const auto& policy = records.policy;
    CHECK(std::make_tuple(policy.normalGroupLimit, policy.normalSpacing, policy.normalReuseDistinctMinimum, policy.excludeJustDepleted, policy.truthCandidateLimit, policy.truthMinerSpacing, policy.truthSelectionBucketSeconds, policy.truthRevealLeaseSeconds) ==
          std::make_tuple(48U, 20.0, 2U, true, 48U, 20.0, 600U, 600U));
    for (std::size_t index = 0; index < records.points.size(); ++index)
    {
        // Points 2942-2961 are the private block checked below.
        if (index >= 2941 && index < 2961)
        {
            continue;
        }
        const auto& row      = root["points"][index];
        const auto& expected = records.points[index];
        CAPTURE(index, expected.id);
        CHECK_FALSE(expected.guildlevePrivateOnly);
        CHECK_FALSE(static_cast<bool>(row["guildleve_private_only"]));
        CHECK(expected.id == row["id"].as<std::uint32_t>());
        CHECK(expected.zoneId == row["zone_id"].as<std::uint32_t>());
        CHECK(expected.placeId == row["place_id"].as<std::uint32_t>());
        CHECK(expected.placeName == row["place_name"].as<std::string>());
        CHECK(expected.gatheringType == row["gathering_type"].as<std::string>());
        CHECK(bahamut::ClassIdValue(expected.classId) == row["class_id"].as<unsigned>());
        CHECK(expected.commandId == row["command_id"].as<std::uint32_t>());
        CHECK(expected.grade == row["grade"].as<unsigned>());
        CHECK(expected.minLevel == row["min_level"].as<unsigned>());
        CHECK(Bits(expected.posX) == RowBits(row, "pos_x"));
        CHECK(Bits(expected.posY) == RowBits(row, "pos_y"));
        CHECK(Bits(expected.posZ) == RowBits(row, "pos_z"));
        CHECK(Bits(expected.rot) == RowBits(row, "rot"));
        CHECK(Bits(expected.radius) == RowBits(row, "radius"));
        CHECK(expected.actorClassId == row["actor_class_id"].as<std::uint32_t>());
        CHECK(expected.itemPoolId == row["item_pool_id"].as<std::uint32_t>());
        CHECK(expected.label == row["label"].as<std::string>());
        CHECK(expected.hidden == row["hidden"].as<bool>());
        CHECK(expected.requiresTruth == row["requires_truth"].as<bool>());
    }
    const std::array<bahamut::map::gathering::GatheringPoint, 20> privateSources = { {
        { 2942, 130, 1008, "Bloodshore", "mining", bahamut::ClassId::Min, 22002, 3, 20, 1122.79F, 45.7F, -928.69F, 0.0F, 4.0F, 1200052, 10081, "mining", true, false, true },
        { 2943, 130, 1008, "Bloodshore", "mining", bahamut::ClassId::Min, 22002, 3, 20, 1122.79F, 45.7F, -928.69F, 0.0F, 4.0F, 1200052, 10081, "mining", true, false, true },
        { 2944, 130, 1008, "Bloodshore", "logging", bahamut::ClassId::Btn, 22003, 3, 20, 1122.79F, 45.7F, -928.69F, 0.0F, 4.0F, 1200054, 10083, "logging", true, false, true },
        { 2945, 130, 1008, "Bloodshore", "logging", bahamut::ClassId::Btn, 22003, 3, 20, 1122.79F, 45.7F, -928.69F, 0.0F, 4.0F, 1200054, 10083, "logging", true, false, true },
        { 2946, 130, 1008, "Bloodshore", "spearfishing", bahamut::ClassId::Fsh, 22008, 3, 20, 1122.79F, 45.7F, -928.69F, 0.0F, 4.0F, 1200057, 10082, "spearfishing", true, false, true },
        { 2947, 130, 1008, "Bloodshore", "spearfishing", bahamut::ClassId::Fsh, 22008, 3, 20, 1122.79F, 45.7F, -928.69F, 0.0F, 4.0F, 1200057, 10082, "spearfishing", true, false, true },
        { 2948, 135, 1009, "Iron Lake", "mining", bahamut::ClassId::Min, 22002, 5, 40, -278.181F, 77.63F, -2260.79F, 0.0F, 4.0F, 1200052, 10091, "mining", true, false, true },
        { 2949, 135, 1009, "Iron Lake", "mining", bahamut::ClassId::Min, 22002, 5, 40, -278.181F, 77.63F, -2260.79F, 0.0F, 4.0F, 1200052, 10091, "mining", true, false, true },
        { 2950, 135, 1009, "Iron Lake", "logging", bahamut::ClassId::Btn, 22003, 5, 40, -278.181F, 77.63F, -2260.79F, 0.0F, 4.0F, 1200054, 10093, "logging", true, false, true },
        { 2951, 135, 1009, "Iron Lake", "logging", bahamut::ClassId::Btn, 22003, 5, 40, -278.181F, 77.63F, -2260.79F, 0.0F, 4.0F, 1200054, 10093, "logging", true, false, true },
        { 2952, 135, 1009, "Iron Lake", "spearfishing", bahamut::ClassId::Fsh, 22008, 5, 40, -278.181F, 77.63F, -2260.79F, 0.0F, 4.0F, 1200057, 10092, "spearfishing", true, false, true },
        { 2953, 135, 1009, "Iron Lake", "spearfishing", bahamut::ClassId::Fsh, 22008, 5, 40, -278.181F, 77.63F, -2260.79F, 0.0F, 4.0F, 1200057, 10092, "spearfishing", true, false, true },
        { 2954, 154, 2016, "Tranquil Paths", "mining", bahamut::ClassId::Min, 22002, 3, 20, 733.5F, -12.0F, 1126.0F, 0.0F, 4.0F, 1200052, 20161, "mining", true, false, true },
        { 2955, 154, 2016, "Tranquil Paths", "mining", bahamut::ClassId::Min, 22002, 3, 20, 733.5F, -12.0F, 1126.0F, 0.0F, 4.0F, 1200052, 20161, "mining", true, false, true },
        { 2956, 154, 2016, "Tranquil Paths", "logging", bahamut::ClassId::Btn, 22003, 3, 20, 733.5F, -12.0F, 1126.0F, 0.0F, 4.0F, 1200054, 20163, "logging", true, false, true },
        { 2957, 154, 2016, "Tranquil Paths", "logging", bahamut::ClassId::Btn, 22003, 3, 20, 733.5F, -12.0F, 1126.0F, 0.0F, 4.0F, 1200054, 20163, "logging", true, false, true },
        { 2958, 154, 2016, "Tranquil Paths", "spearfishing", bahamut::ClassId::Fsh, 22008, 3, 20, 733.5F, -12.0F, 1126.0F, 0.0F, 4.0F, 1200057, 20162, "spearfishing", true, false, true },
        { 2959, 154, 2016, "Tranquil Paths", "spearfishing", bahamut::ClassId::Fsh, 22008, 3, 20, 733.5F, -12.0F, 1126.0F, 0.0F, 4.0F, 1200057, 20162, "spearfishing", true, false, true },
        { 2960, 151, 2013, "Nine Ivies", "spearfishing", bahamut::ClassId::Fsh, 22008, 5, 40, 1702.0F, 20.0F, -862.0F, 0.0F, 4.0F, 1200057, 20132, "spearfishing", true, false, true },
        { 2961, 151, 2013, "Nine Ivies", "spearfishing", bahamut::ClassId::Fsh, 22008, 5, 40, 1702.0F, 20.0F, -862.0F, 0.0F, 4.0F, 1200057, 20132, "spearfishing", true, false, true },
    } };
    for (const auto& expected : privateSources)
    {
        const std::size_t position = expected.id - 1;
        const auto&       actual   = records.points[position];
        const auto&       row      = root["points"][position];
        CAPTURE(expected.id);
        CHECK(actual.guildlevePrivateOnly);
        CHECK(row["guildleve_private_only"].as<bool>());
        CHECK(std::make_tuple(actual.id, actual.zoneId, actual.placeId, actual.placeName, actual.gatheringType, actual.classId, actual.commandId, actual.grade, actual.minLevel, Bits(actual.posX), Bits(actual.posY), Bits(actual.posZ), Bits(actual.rot), Bits(actual.radius), actual.actorClassId, actual.itemPoolId, actual.label, actual.hidden, actual.requiresTruth) ==
              std::make_tuple(expected.id, expected.zoneId, expected.placeId, expected.placeName, expected.gatheringType, expected.classId, expected.commandId, expected.grade, expected.minLevel, Bits(expected.posX), Bits(expected.posY), Bits(expected.posZ), Bits(expected.rot), Bits(expected.radius), expected.actorClassId, expected.itemPoolId, expected.label, expected.hidden, expected.requiresTruth));
    }
    for (std::size_t index = 0; index < records.pools.size(); ++index)
    {
        const auto& row      = root["pools"][index];
        const auto& expected = records.pools[index];
        CAPTURE(index, expected.id);
        CHECK(expected.id == row["id"].as<std::uint32_t>());
        CHECK(expected.placeId == row["place_id"].as<std::uint32_t>());
        CHECK(expected.actionCommand == row["action_command"].as<std::uint32_t>());
        CHECK(expected.gatheringType == row["gathering_type"].as<std::string>());
        CHECK(expected.minLevel == row["min_level"].as<unsigned>());
        CHECK(expected.label == row["label"].as<std::string>());
    }
    std::size_t questGated = 0;
    for (std::size_t index = 0; index < records.entries.size(); ++index)
    {
        const auto& row      = root["pool_items"][index];
        const auto& expected = records.entries[index];
        CAPTURE(index, expected.poolId, expected.itemId);
        CHECK(expected.poolId == row["pool_id"].as<std::uint32_t>());
        CHECK(expected.itemId == row["item_id"].as<std::uint32_t>());
        CHECK(expected.itemName == row["item_name"].as<std::string>());
        CHECK(expected.weight == row["weight"].as<int>());
        CHECK(expected.minQuantity == row["min_quantity"].as<unsigned>());
        CHECK(expected.maxQuantity == row["max_quantity"].as<unsigned>());
        CHECK(expected.sweetSpot.has_value() == static_cast<bool>(row["sweet_spot"]));
        if (row["sweet_spot"])
        {
            CHECK(expected.sweetSpot == row["sweet_spot"].as<int>());
        }
        CHECK(expected.requiredQuestId.has_value() == static_cast<bool>(row["required_quest_id"]));
        if (row["required_quest_id"])
        {
            ++questGated;
            CHECK(expected.requiredQuestId == 110460U);
            CHECK(expected.minPhase == 7U);
        }
        else
        {
            CHECK(expected.minPhase == 0U);
        }
    }
    CHECK(questGated == 9);
}

TEST_CASE("Gathering catalog keeps spear points in the fishing pool namespace", "[map][data][gathering][fishing]")
{
    const auto acquired = bahamut::map::LoadActivityCatalogs();
    INFO(acquired.message);
    REQUIRE(acquired.Succeeded());
    const auto& catalog = *acquired.gathering;
    REQUIRE(catalog.Policy().has_value());
    CHECK(catalog.Points().size() == 3341);
    CHECK(acquired.fishing->Areas().size() == 60);

    // The private points overlap land pool ids and stay out of the usable set.
    const auto                 usablePoints = catalog.UsablePoints(*acquired.fishing);
    std::vector<std::uint32_t> rejectedPointIds;
    std::vector<std::uint32_t> privatePointIds;
    for (const auto& point : catalog.Points())
    {
        if (std::none_of(usablePoints.begin(), usablePoints.end(), [&](const auto* usable)
                         {
                             return usable->id == point.id;
                         }))
        {
            rejectedPointIds.push_back(point.id);
        }
        if (point.guildlevePrivateOnly)
        {
            privatePointIds.push_back(point.id);
        }
    }
    CHECK(catalog.RejectedPointCount(*acquired.fishing) == 20);
    CHECK(privatePointIds.size() == 20);
    CHECK(rejectedPointIds == privatePointIds);
    CHECK(std::count_if(usablePoints.begin(), usablePoints.end(), [](const auto* point)
                        {
                            return point->id >= 2962 && point->id <= 3341;
                        }) == 380);
    std::size_t spearPoints = 0;
    for (const auto& point : catalog.Points())
    {
        if (point.guildlevePrivateOnly || point.gatheringType != "spearfishing")
        {
            continue;
        }
        ++spearPoints;
        const auto* land  = catalog.PoolById(point.itemPoolId);
        const auto* spear = acquired.fishing->PoolById(point.itemPoolId);
        REQUIRE(land != nullptr);
        REQUIRE(spear != nullptr);
        CHECK(land->gatheringType != "spearfishing");
        CHECK(spear->gatheringType == "spearfishing");
    }
    CHECK(spearPoints == 157);
}

TEST_CASE("Gathering catalog rejects invalid authoring", "[map][data][gathering]")
{
    struct Case
    {
        std::string text;
        const char* fragment;
    };

    const std::string noPolicy = Document("");
    const std::string noPoints = Document().substr(0, Document().find("points:"));
    const Case        cases[]  = {
        // Selection policy.
        { noPolicy, "policy must be a record" },
        { Replace(Document(), kPolicy, "policy: 5"), "policy must be a record" },
        { Replace(Document(), "normal_group_limit: 48, ", ""), "policy.normal_group_limit" },
        { Replace(Document(), "normal_group_limit: 48", "normal_group_limit: 0"), "policy.normal_group_limit" },
        { Replace(Document(), "normal_group_limit: 48", "normal_group_limit: 1.5"), "policy.normal_group_limit" },
        { Replace(Document(), "normal_group_limit: 48", "normal_group_limit: \"48\""), "policy.normal_group_limit" },
        { Replace(Document(), "normal_group_limit: 48", "normal_group_limit: 4294967296"), "policy.normal_group_limit" },
        { Replace(Document(), "normal_spacing: 20", "normal_spacing: 0"), "policy.normal_spacing" },
        { Replace(Document(), "normal_spacing: 20", "normal_spacing: .inf"), "policy.normal_spacing" },
        { Replace(Document(), "normal_reuse_distinct_minimum: 2", "normal_reuse_distinct_minimum: 0"), "policy.normal_reuse_distinct_minimum" },
        { Replace(Document(), "exclude_just_depleted: true", "exclude_just_depleted: false"), "policy.exclude_just_depleted" },
        { Replace(Document(), "exclude_just_depleted: true", "exclude_just_depleted: 1"), "policy.exclude_just_depleted" },
        { Replace(Document(), "exclude_just_depleted: true", "exclude_just_depleted: yes"), "policy.exclude_just_depleted" },
        { Replace(Document(), "truth_candidate_limit: 48", "truth_candidate_limit: 0"), "policy.truth_candidate_limit" },
        { Replace(Document(), "truth_miner_spacing: 20", "truth_miner_spacing: -1"), "policy.truth_miner_spacing" },
        { Replace(Document(), "truth_selection_bucket_seconds: 600", "truth_selection_bucket_seconds: 0"), "policy.truth_selection_bucket_seconds" },
        { Replace(Document(), "truth_reveal_lease_seconds: 600}", "truth_reveal_lease_seconds: 0}"), "policy.truth_reveal_lease_seconds" },
        { Replace(Document(), "truth_reveal_lease_seconds: 600}", "truth_reveal_lease_seconds: 600, unrecognized: 1}"), "unknown YAML field: unrecognized" },
        // Sections and rows.
        { Replace(Document(), "points:", "pointz:"), "unknown YAML field: pointz" },
        { noPoints, "points must be a sequence" },
        { Replace(Document(), "pools:\n  - {", "pools: 5\n#  - {"), "pools must be a sequence" },
        { Replace(Document(), std::string(kPoint), "  - 5"), "points[1] must be a record" },
        { Replace(Document(), std::string(kPoint), "  - false"), "points[1] must be a record" },
        { Replace(Document(), "{id: 1, place_id", "{id: 1, id: 2, place_id"), "duplicate YAML key: id" },
        { Document(kPolicy, Twice(kPool)), "pools[2].id duplicates" },
        { Document(kPolicy, kPool, Twice(kItem)), "pool_items[2].pool_id,item_id duplicates" },
        { Document(kPolicy, kPool, kItem, Twice(kPoint)), "points[2].id duplicates" },
        // Point fields.
        { Replace(Document(), "grade: 1, ", ""), "points[1].grade" },
        { Replace(Document(), "grade: 1,", "grade: 0,"), "points[1].grade" },
        { Replace(Document(), "{id: 1, place_id", "{id: \"1\", place_id"), "points[1].id" },
        { Replace(Document(), "{id: 1, place_id", "{id: -1, place_id"), "points[1].id" },
        { Replace(Document(), "{id: 1, place_id", "{id: 4294967296, place_id"), "points[1].id" },
        { Replace(Document(), "{id: 1, place_id", "{id: 1.5, place_id"), "points[1].id" },
        { Replace(Document(), "hidden: false", "hidden: 0"), "points[1].hidden" },
        { Replace(Document(), "hidden: false", "hidden: \"false\""), "points[1].hidden" },
        { Replace(Document(), "requires_truth: false", "requires_truth: no"), "points[1].requires_truth" },
        { Replace(Document(), "requires_truth: false}", "requires_truth: false, guildleve_private_only: 1}"), "points[1].guildleve_private_only" },
        { Replace(Document(), "requires_truth: false}", "requires_truth: false, guildleve_private_only: \"true\"}"), "points[1].guildleve_private_only" },
        { Replace(Document(), "pos_x: 399.871", "pos_x: .inf"), "points[1].pos_x" },
        { Replace(Document(), "pos_x: 399.871", "pos_x: 1e100"), "points[1].pos_x" },
        { Replace(Document(), "requires_truth: false}", "requires_truth: false, unknown: 1}"), "unknown YAML field: unknown" },
        // Pool item fields.
        { Replace(Document(), "sweet_spot: 1}", "sweet_spot: -6}"), "pool_items[1].sweet_spot" },
        { Replace(Document(), "sweet_spot: 1}", "sweet_spot: 1, min_phase: 1}"), "pool_items[1].required_quest_id" },
        { Replace(Document(), "sweet_spot: 1}", "sweet_spot: 1, required_quest_id: 0}"), "pool_items[1].required_quest_id" },
    };
    for (const auto& item : cases)
    {
        INFO(item.text);
        CHECK_THROWS_WITH(Dataset::Decode(item.text), Catch::Matchers::ContainsSubstring(item.fragment));
    }
}

TEST_CASE("Gathering catalog keeps optional columns", "[map][data][gathering]")
{
    std::string text   = Replace(Document(), "sweet_spot: 1}", "required_quest_id: 110460}");
    text               = Replace(text, "requires_truth: false}", "requires_truth: true, guildleve_private_only: true}");
    const auto records = Dataset::Decode(text);
    REQUIRE(records.entries.size() == 1);
    CHECK_FALSE(records.entries.front().sweetSpot.has_value());
    CHECK(records.entries.front().requiredQuestId == 110460U);
    CHECK(records.entries.front().minPhase == 0U);
    REQUIRE(records.points.size() == 1);
    CHECK(records.points.front().requiresTruth);
    CHECK(records.points.front().guildlevePrivateOnly);
    CHECK(records.points.front().radius == 4.0F);
    CHECK(records.points.front().posX == 399.871F);

    const auto plain = Dataset::Decode(Document());
    CHECK(plain.entries.front().sweetSpot == 1);
    CHECK_FALSE(plain.entries.front().requiredQuestId.has_value());
    CHECK_FALSE(plain.points.front().guildlevePrivateOnly);
    CHECK(plain.policy.normalSpacing == 20.0);

    const auto nullPrivate = Dataset::Decode(Replace(Document(), "requires_truth: false}", "requires_truth: false, guildleve_private_only: null}"));
    CHECK_FALSE(nullPrivate.points.front().guildlevePrivateOnly);

    const auto zeroSweet = Dataset::Decode(Replace(Document(), "sweet_spot: 1}", "sweet_spot: 0}"));
    CHECK(zeroSweet.entries.front().sweetSpot == 0);

    const auto empty = Dataset::Decode(std::string(kPolicy) + "\npools: []\npool_items: []\npoints: []\n");
    CHECK(empty.points.empty());
    CHECK(empty.pools.empty());
    CHECK(empty.entries.empty());
}

TEST_CASE("Gathering catalog loader prefixes the path", "[map][data][gathering]")
{
    const auto records = bahamut::map::data::LoadGatheringCatalog();
    CHECK(records.points.size() == 3341);
    CHECK_THROWS_WITH(bahamut::map::data::LoadGatheringCatalog("data/missing-gathering.yaml"), Catch::Matchers::StartsWith("data/missing-gathering.yaml: "));

    const TempCatalog broken(Replace(Document(), "grade: 1,", "grade: 0,"));
    CHECK_THROWS_WITH(bahamut::map::data::LoadGatheringCatalog(broken.path), Catch::Matchers::ContainsSubstring(broken.path.generic_string() + ": points[1].grade"));
}

TEST_CASE("Activity catalogs publish both or neither", "[map][data][gathering][fishing]")
{
    const TempCatalog broken(Replace(Document(), "grade: 1,", "grade: 0,"));
    const TempCatalog minimal(Document());

    const auto badGathering = bahamut::map::LoadActivityCatalogs(broken.path);
    CHECK_FALSE(badGathering.Succeeded());
    CHECK(badGathering.gathering == nullptr);
    CHECK(badGathering.fishing == nullptr);
    CHECK(badGathering.message.find("points[1].grade") != std::string::npos);

    const auto missingGathering = bahamut::map::LoadActivityCatalogs("data/missing-gathering.yaml");
    CHECK_FALSE(missingGathering.Succeeded());
    CHECK(missingGathering.gathering == nullptr);
    CHECK(missingGathering.fishing == nullptr);
    CHECK(missingGathering.message.find("data/missing-gathering.yaml") != std::string::npos);

    const auto missingFishing = bahamut::map::LoadActivityCatalogs("data/gathering.yaml", "data/missing-fishing.yaml");
    CHECK_FALSE(missingFishing.Succeeded());
    CHECK(missingFishing.gathering == nullptr);
    CHECK(missingFishing.fishing == nullptr);
    CHECK(missingFishing.message.find("data/missing-fishing.yaml") != std::string::npos);

    const auto accepted = bahamut::map::LoadActivityCatalogs(minimal.path);
    INFO(accepted.message);
    REQUIRE(accepted.Succeeded());
    CHECK(accepted.gathering->Points().size() == 1);
    CHECK(accepted.fishing->Areas().size() == 60);
}
