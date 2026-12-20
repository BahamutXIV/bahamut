#include "environment/weather_rotation.h"

#include "environment/region_weather_pool.h"
#include "hash/splitmix64.h"
#include "log/log.h"
#include "yaml_parser.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <system_error>

namespace bahamut::map
{
namespace
{

std::uint16_t WeatherId(const yaml::Node& node, const char* field)
{
    const auto value = yaml::Required<std::uint32_t>(node, field);
    if (value > std::numeric_limits<std::uint16_t>::max())
    {
        throw std::runtime_error("weather ID exceeds u16");
    }
    return static_cast<std::uint16_t>(value);
}

std::vector<std::uint32_t> ZoneIds(const yaml::Node& root, const char* field)
{
    const auto node = root[field];
    if (!node.IsSequence())
    {
        throw std::runtime_error("expected zone sequence");
    }
    std::vector<std::uint32_t> zones;
    for (const auto& entry : node)
    {
        const auto id = entry.as<std::uint32_t>();
        if (id == 0 || std::find(zones.begin(), zones.end(), id) != zones.end())
        {
            throw std::runtime_error("zero or duplicate zone ID");
        }
        zones.push_back(id);
    }
    return zones;
}

// The record's own region field is the identity; directory names are only slugs.
std::uint16_t declaredRegion(const std::string_view text)
{
    try
    {
        return WeatherId(yaml::Read(text), "region");
    }
    catch (const std::exception&)
    {
        return 0;
    }
}

std::vector<std::filesystem::path> groupPaths(const std::filesystem::path& directory)
{
    std::vector<std::filesystem::path> paths;
    const auto                         regions = directory / "regions";
    std::error_code                    error;
    if (!std::filesystem::exists(regions, error) && !error)
    {
        return paths;
    }
    for (std::filesystem::directory_iterator it(regions, error), end; !error && it != end; it.increment(error))
    {
        std::error_code entryError;
        auto            candidate = it->path() / "weather_rotation.yaml";
        if (it->is_directory(entryError) && std::filesystem::is_regular_file(candidate, entryError))
        {
            paths.push_back(std::move(candidate));
        }
    }
    if (error)
    {
        ShowErrorFmt("weather rotation cannot scan {}: {}", regions.generic_string(), error.message());
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}

std::string readGroup(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        throw std::runtime_error("cannot read " + path.generic_string());
    }
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

} // namespace

WeatherRotation WeatherRotation::Parse(const std::string_view text, const std::span<const std::uint16_t> membership)
{
    WeatherRotation group;
    bool            declaredZones = false;
    try
    {
        const auto root = yaml::Read(text);
        yaml::Fields(root, { "region", "field_zones", "city_zones", "weather", "links" });
        group.region_     = WeatherId(root, "region");
        group.fieldZones_ = ZoneIds(root, "field_zones");
        group.cityZones_  = ZoneIds(root, "city_zones");
        if (group.region_ == 0 || group.fieldZones_.empty() ||
            std::any_of(group.cityZones_.begin(), group.cityZones_.end(), [&](const auto id)
                        {
                            return std::find(group.fieldZones_.begin(), group.fieldZones_.end(), id) != group.fieldZones_.end();
                        }))
        {
            throw std::runtime_error("expected a region with disjoint field and city zones");
        }
        declaredZones = true;
        if (!root["weather"].IsSequence() || root["weather"].size() == 0 || !root["links"].IsSequence())
        {
            throw std::runtime_error("expected a nonempty weather group with links");
        }
        const auto supported = [membership](const std::uint16_t id)
        {
            return std::find(membership.begin(), membership.end(), id) != membership.end();
        };
        for (const auto& entry : root["weather"])
        {
            yaml::Fields(entry, { "id", "weight" });
            const auto id     = WeatherId(entry, "id");
            const auto weight = yaml::Required<std::uint32_t>(entry, "weight");
            if (!supported(id) || std::any_of(group.entries_.begin(), group.entries_.end(), [id](const auto& row)
                                              {
                                                  return row.id == id;
                                              }))
            {
                throw std::runtime_error("unsupported or duplicate weather candidate");
            }
            group.entries_.push_back({ id, weight });
            group.totalWeight_ += weight;
        }
        if (group.totalWeight_ == 0)
        {
            throw std::runtime_error("weather weights sum to zero");
        }
        for (const auto& entry : root["links"])
        {
            yaml::Fields(entry, { "from", "to" });
            const auto from = WeatherId(entry, "from");
            const auto to   = WeatherId(entry, "to");
            if (!supported(to) ||
                std::none_of(group.entries_.begin(), group.entries_.end(), [from](const auto& row)
                             {
                                 return row.id == from;
                             }) ||
                std::any_of(group.links_.begin(), group.links_.end(), [from](const auto& row)
                            {
                                return row.first == from;
                            }))
            {
                throw std::runtime_error("unsupported or duplicate city link");
            }
            group.links_.emplace_back(from, to);
        }
    }
    catch (const std::exception& error)
    {
        ShowErrorFmt("weather rotation region {} rejected: {}; serving 8001", group.region_, error.what());
        if (!declaredZones)
        {
            return {};
        }
        // Keep valid zone ownership so rejected rosters still get scheduled clear weather.
        group.entries_.clear();
        group.links_.clear();
        group.totalWeight_ = 0;
    }
    return group;
}

std::vector<WeatherRotation> WeatherRotation::LoadAll(const std::filesystem::path& directory, const RegionWeatherPoolRegistry& pools)
{
    std::vector<WeatherRotation>       loaded;
    std::vector<std::filesystem::path> loadedPaths;
    for (const auto& path : groupPaths(directory))
    {
        std::string text;
        try
        {
            text = readGroup(path);
        }
        catch (const std::exception& error)
        {
            ShowErrorFmt("weather rotation rejected {}: {}; serving 8001", path.generic_string(), error.what());
        }
        const auto region = declaredRegion(text);
        auto       group  = region == 0 ? WeatherRotation{}
                                        : Parse(text, pools.Contains(region) ? pools.PoolFor(region) : std::span<const std::uint16_t>{});
        if (group.Region() == 0)
        {
            ShowErrorFmt("weather rotation {} is unreadable or lacks a region and zone declaration; skipping group", path.generic_string());
            continue;
        }
        loaded.push_back(std::move(group));
        loadedPaths.push_back(path);
    }
    // Lowest region wins a conflict, whatever the directory slugs sort like.
    std::vector<std::size_t> order(loaded.size());
    std::iota(order.begin(), order.end(), std::size_t{ 0 });
    std::stable_sort(order.begin(), order.end(), [&](const auto left, const auto right)
                     {
                         return loaded[left].Region() < loaded[right].Region();
                     });
    std::vector<WeatherRotation> groups;
    for (const auto index : order)
    {
        auto&      group  = loaded[index];
        const auto region = group.Region();
        if (std::any_of(groups.begin(), groups.end(), [&](const auto& existing)
                        {
                            return existing.Region() == region ||
                                   std::any_of(group.fieldZones_.begin(), group.fieldZones_.end(), [&](const auto id)
                                               {
                                                   return existing.Contains(id);
                                               }) ||
                                   std::any_of(group.cityZones_.begin(), group.cityZones_.end(), [&](const auto id)
                                               {
                                                   return existing.Contains(id);
                                               });
                        }))
        {
            ShowErrorFmt("weather rotation {} conflicts with an earlier region or zone; skipping group", loadedPaths[index].generic_string());
            continue;
        }
        groups.push_back(std::move(group));
    }
    return groups;
}

bool WeatherRotation::Valid() const noexcept
{
    return totalWeight_ != 0;
}

std::uint16_t WeatherRotation::Region() const noexcept
{
    return region_;
}

bool WeatherRotation::Contains(const std::uint32_t zoneId) const noexcept
{
    return std::find(fieldZones_.begin(), fieldZones_.end(), zoneId) != fieldZones_.end() ||
           std::find(cityZones_.begin(), cityZones_.end(), zoneId) != cityZones_.end();
}

std::span<const WeightedWeather> WeatherRotation::Entries() const noexcept
{
    return entries_;
}

std::uint16_t WeatherRotation::Select(const std::uint32_t zoneId, const std::uint64_t unixMillis) const noexcept
{
    if (!Valid() || !Contains(zoneId))
    {
        return 8001U;
    }
    const auto block = unixMillis / kWeatherRotationBlockMillis;
    auto       roll  = hash::SplitMix64(block * 65536U + region_) % totalWeight_;
    for (const auto& entry : entries_)
    {
        if (roll < entry.weight)
        {
            if (std::find(cityZones_.begin(), cityZones_.end(), zoneId) != cityZones_.end())
            {
                for (const auto& [from, to] : links_)
                {
                    if (entry.id == from)
                    {
                        return to;
                    }
                }
            }
            return entry.id;
        }
        roll -= entry.weight;
    }
    return 8001U;
}

} // namespace bahamut::map
