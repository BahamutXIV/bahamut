#include "dataset.h"
#include "data/datasets/activity_yaml_row.h"
#include "lua/activity_catalog_rows.h"
#include "yaml_parser.h"

#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

namespace bahamut::map::data::fishing_catalog
{

using activity_yaml::ReadRows;

Records Dataset::Decode(std::string_view text)
{
    const yaml::Node root = yaml::Read(text);
    yaml::Fields(root, { "pools", "pool_items", "bait_rules", "areas" });
    Records result;
    result.pools = ReadRows<fishing::FishingPool>(
        root, "pools", { "id", "place_id", "gathering_type", "grade", "water_type", "label" }, [](const auto& row)
        {
            return activity_records::fish::MakePool(row);
        },
        [](const auto& value)
        {
            return value.id;
        },
        "id");
    result.entries = ReadRows<fishing::FishingPoolEntry>(
        root, "pool_items", { "pool_id", "item_id", "weight", "min_depth", "max_depth", "sweet_spot", "difficulty", "min_rank", "required_quest_id", "min_phase" }, [](const auto& row)
        {
            return activity_records::fish::MakeEntry(row);
        },
        [](const auto& value)
        {
            return std::pair{ value.poolId, value.itemId };
        },
        "pool_id,item_id");
    result.areas = ReadRows<fishing::FishingArea>(
        root, "areas", { "id", "zone_id", "place_id", "place_name", "region", "grade", "anchor_x", "anchor_z", "fishing_pool_id", "spearfishing_pool_id", "water_type" }, [](const auto& row)
        {
            return activity_records::fish::MakeArea(row);
        },
        [](const auto& value)
        {
            return std::pair{ value.zoneId, value.placeId };
        },
        "zone_id,place_id");
    result.baitRules = ReadRows<fishing::FishingBaitRule>(
        root, "bait_rules", { "item_id", "water_type", "pool_id", "bite_bonus", "weight_multiplier", "lure_loss_chance" }, [](const auto& row)
        {
            return activity_records::fish::MakeBaitRule(row);
        },
        [](const auto& value)
        {
            return std::tuple{ value.itemId, value.waterType, value.poolId };
        },
        "item_id,water_type,pool_id");
    std::set<std::uint32_t> areaIds;
    for (std::size_t index = 0; index < result.areas.size(); ++index)
    {
        if (!areaIds.insert(result.areas[index].id).second)
        {
            throw std::runtime_error("areas[" + std::to_string(index + 1) + "].id duplicates a primary key");
        }
    }
    return result;
}

} // namespace bahamut::map::data::fishing_catalog
