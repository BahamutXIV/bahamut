#include "dataset.h"
#include "data/datasets/activity_yaml_row.h"
#include "lua/activity_catalog_rows.h"
#include "yaml_parser.h"

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace bahamut::map::data::gathering_catalog
{
namespace
{

using activity_yaml::ReadRows;
using activity_yaml::YamlRow;

gathering::NodeSelectionPolicy readNodeSelectionPolicy(const yaml::Node& root)
{
    const yaml::Node table = root["policy"];
    if (!table.IsDefined() || !table.IsMap())
    {
        throw std::runtime_error("policy must be a record");
    }
    try
    {
        yaml::Fields(table, { "normal_group_limit", "normal_spacing", "normal_reuse_distinct_minimum", "exclude_just_depleted", "truth_candidate_limit", "truth_miner_spacing", "truth_selection_bucket_seconds", "truth_reveal_lease_seconds" });
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(std::string("policy: ") + error.what());
    }
    const YamlRow row(table, "policy");
    const auto    positiveInteger = [&](const char* field)
    {
        const auto value = activity_records::ReadUInt32(row, field);
        if (!value || *value == 0)
        {
            row.InvalidField(field);
        }
        return *value;
    };
    const auto spacing = [&](const char* field)
    {
        const auto value = activity_records::ReadDouble(row, field);
        if (!value || *value <= 0.0 || !std::isfinite(*value * *value))
        {
            row.InvalidField(field);
        }
        return *value;
    };
    if (!row.Bool("exclude_just_depleted"))
    {
        row.InvalidField("exclude_just_depleted");
    }
    return { positiveInteger("normal_group_limit"), spacing("normal_spacing"), positiveInteger("normal_reuse_distinct_minimum"), true, positiveInteger("truth_candidate_limit"), spacing("truth_miner_spacing"), positiveInteger("truth_selection_bucket_seconds"), positiveInteger("truth_reveal_lease_seconds") };
}

} // namespace

Records Dataset::Decode(std::string_view text)
{
    const yaml::Node root = yaml::Read(text);
    yaml::Fields(root, { "policy", "pools", "pool_items", "points" });
    Records result;
    result.policy = readNodeSelectionPolicy(root);
    result.points = ReadRows<gathering::GatheringPoint>(
        root, "points", { "id", "zone_id", "place_id", "place_name", "gathering_type", "class_id", "command_id", "grade", "min_level", "pos_x", "pos_y", "pos_z", "rot", "radius", "actor_class_id", "item_pool_id", "label", "hidden", "requires_truth", "guildleve_private_only" }, [](const auto& row)
        {
            auto point = activity_records::land::MakePoint(row);
            if (point)
            {
                point->guildlevePrivateOnly = row.Bool("guildleve_private_only", true);
            }
            return point;
        },
        [](const auto& value)
        {
            return value.id;
        },
        "id");
    result.pools = ReadRows<gathering::LandGatheringPool>(
        root, "pools", { "id", "place_id", "action_command", "gathering_type", "min_level", "label" }, [](const auto& row)
        {
            return activity_records::land::MakePool(row);
        },
        [](const auto& value)
        {
            return value.id;
        },
        "id");
    result.entries = ReadRows<gathering::LandGatheringPoolEntry>(
        root, "pool_items", { "pool_id", "item_id", "item_name", "weight", "min_quantity", "max_quantity", "sweet_spot", "required_quest_id", "min_phase" }, [](const auto& row)
        {
            return activity_records::land::MakeEntry(row);
        },
        [](const auto& value)
        {
            return std::pair{ value.poolId, value.itemId };
        },
        "pool_id,item_id");
    return result;
}

} // namespace bahamut::map::data::gathering_catalog
