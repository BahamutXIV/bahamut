#include "open_world_coffers.h"

#include "data/loader.h"
#include "yaml_parser.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace bahamut::map::data
{

void RequireCofferEntry(bool valid)
{
    if (!valid)
    {
        throw std::runtime_error("invalid open-world coffer entry");
    }
}

namespace
{

void validateWeights(std::uint64_t total)
{
    RequireCofferEntry(total > 0 && total <= std::numeric_limits<std::uint32_t>::max());
}

} // namespace

std::vector<OpenWorldCoffer> ParseOpenWorldCoffers(
    std::string_view text, std::span<const MapLuaItemEntry> items)
{
    const auto root = yaml::Read(text);
    yaml::Fields(root, { "coffers" });
    const auto rows = root["coffers"];
    RequireCofferEntry(rows && rows.IsSequence() && rows.size() > 0);
    std::set<std::string>        ids;
    std::vector<OpenWorldCoffer> result;
    const auto                   itemExists = [items](std::uint32_t id)
    {
        return id != 0 && std::any_of(items.begin(), items.end(), [id](const auto& item)
                                      {
                                          return item.itemId == id && item.category.starts_with("Normal/");
                                      });
    };
    for (const auto& row : rows)
    {
        yaml::Fields(row, { "id", "name", "zone", "key_item", "respawn_seconds", "positions", "loot", "gil_min", "gil_max" });
        OpenWorldCoffer coffer;
        coffer.id             = yaml::Required<std::string>(row, "id");
        coffer.name           = yaml::Required<std::string>(row, "name");
        coffer.zoneId         = yaml::Required<std::uint32_t>(row, "zone");
        coffer.keyItemId      = yaml::Required<std::uint32_t>(row, "key_item");
        coffer.respawnSeconds = yaml::Required<std::uint32_t>(row, "respawn_seconds");
        coffer.gilMin         = row["gil_min"] ? row["gil_min"].as<std::uint32_t>() : 0;
        coffer.gilMax         = row["gil_max"] ? row["gil_max"].as<std::uint32_t>() : 0;
        RequireCofferEntry(coffer.gilMin <= coffer.gilMax && coffer.gilMax <= 9999);
        RequireCofferEntry(!coffer.id.empty() && coffer.id.size() <= 64 && ids.insert(coffer.id).second && coffer.zoneId != 0);
        RequireCofferEntry(std::all_of(coffer.id.begin(), coffer.id.end(), [](unsigned char c)
                                       {
                                           return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
                                       }));
        RequireCofferEntry(!coffer.name.empty() && coffer.name.size() <= 25 &&
                           std::all_of(coffer.name.begin(), coffer.name.end(), [](unsigned char c)
                                       {
                                           return c >= 32 && c <= 126;
                                       }));
        RequireCofferEntry(itemExists(coffer.keyItemId) && coffer.respawnSeconds > 0 && coffer.respawnSeconds <= 86400);
        RequireCofferEntry(row["positions"].IsSequence() && row["positions"].size() == 1);
        std::set<std::tuple<double, double, double>> coordinates;
        std::uint64_t                                positionWeight = 0;
        for (const auto& point : row["positions"])
        {
            yaml::Fields(point, { "x", "y", "z", "rotation", "weight" });
            CofferPosition candidate;
            candidate.position = { yaml::Required<double>(point, "x"), yaml::Required<double>(point, "y"), yaml::Required<double>(point, "z"), yaml::Required<double>(point, "rotation") };
            candidate.weight   = yaml::Required<std::uint32_t>(point, "weight");
            const auto& pos    = candidate.position;
            RequireCofferEntry(std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(pos.z) && std::isfinite(pos.rotation));
            RequireCofferEntry(candidate.weight > 0 && coordinates.emplace(pos.x, pos.y, pos.z).second);
            positionWeight += candidate.weight;
            coffer.positions.push_back(candidate);
        }
        validateWeights(positionWeight);
        RequireCofferEntry(row["loot"].IsSequence() && row["loot"].size() > 0);
        std::set<std::uint32_t> lootItems;
        std::uint64_t           lootWeight = 0;
        for (const auto& loot : row["loot"])
        {
            yaml::Fields(loot, { "item", "quantity", "weight", "min_quantity" });
            CofferLoot reward{ yaml::Required<std::uint32_t>(loot, "item"), yaml::Required<std::uint32_t>(loot, "quantity"), yaml::Required<std::uint32_t>(loot, "weight") };
            reward.minQuantity = loot["min_quantity"] ? loot["min_quantity"].as<std::uint32_t>() : reward.quantity;
            RequireCofferEntry(itemExists(reward.itemId) && reward.itemId != coffer.keyItemId && lootItems.insert(reward.itemId).second);
            RequireCofferEntry(reward.quantity > 0 && reward.quantity <= 9999 && reward.minQuantity <= reward.quantity && reward.weight > 0);
            lootWeight += reward.weight;
            coffer.loot.push_back(reward);
        }
        validateWeights(lootWeight);
        result.push_back(std::move(coffer));
    }
    return result;
}

std::vector<OpenWorldCoffer> LoadOpenWorldCoffers(
    std::span<const MapLuaItemEntry> items, const std::filesystem::path& path)
{
    return ParseOpenWorldCoffers(ReadFile(path), items);
}

} // namespace bahamut::map::data
