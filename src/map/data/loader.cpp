#include "loader.h"

#include "db/database.h"
#include "lua/map_lua_item_data.h"
#include "mob/mob_parts.h"
#include "mob/monster_speeds.h"
#include "yaml_parser.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace bahamut::map::data
{

std::string ReadFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        throw std::runtime_error("cannot read " + path.generic_string());
    }
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

namespace
{

std::map<std::uint32_t, MobRaceAffinity> raceAffinities;

struct LootCatalogView
{
    yaml::Node                       itemPins;
    std::filesystem::path            pinPath;
    std::span<const MapLuaItemEntry> items;
};

// The native id behind an item pin symbol. It must be in the item catalog.
std::uint32_t resolveItem(const std::string& symbol, const std::string& locator, const LootCatalogView& catalog)
{
    std::uint32_t itemId{};
    try
    {
        const auto pin = catalog.itemPins[symbol];
        if (!pin || pin.IsNull())
        {
            throw std::runtime_error("unknown item symbol");
        }
        std::int64_t referencedId{};
        if (pin.IsMap())
        {
            yaml::Fields(pin, { "id", "source_id" });
            referencedId = yaml::Required<std::int64_t>(pin, "id");
        }
        else
        {
            referencedId = pin.as<std::int64_t>();
        }
        if (referencedId <= 0 || static_cast<std::uint64_t>(referencedId) > std::numeric_limits<std::uint32_t>::max())
        {
            throw std::runtime_error("referenced item id value " + std::to_string(referencedId) +
                                     " must be a nonzero uint32 integer");
        }
        itemId = static_cast<std::uint32_t>(referencedId);
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(locator + " (" + catalog.pinPath.generic_string() + "): " + error.what());
    }
    if (std::none_of(catalog.items.begin(), catalog.items.end(), [itemId](const MapLuaItemEntry& item)
                     {
                         return item.itemId == itemId;
                     }))
    {
        throw std::runtime_error(locator + " id " + std::to_string(itemId) + " absent from item catalog");
    }
    return itemId;
}

void resolveLoot(mobs::Template& definition, const LootCatalogView& catalog)
{
    if (definition.authoredDrops.empty())
    {
        return;
    }
    std::vector<mobs::LootDrop> drops;
    for (std::size_t index = 0; index < definition.authoredDrops.size(); ++index)
    {
        const auto&       row     = definition.authoredDrops[index];
        const std::string locator = "template " + definition.name + " loot.drops[" +
                                    std::to_string(index) + "].item " + row.item;
        drops.push_back({ resolveItem(row.item, locator, catalog), row.quantity, row.chancePercent, row.requiredPart });
    }
    definition.loot = std::make_shared<const mobs::LootDefinition>(mobs::LootDefinition{ std::move(drops) });
}

// classes: { <actor class>: [{ item, quantity, chance }] }, chance a percent in (0, 100].
std::map<std::uint32_t, std::shared_ptr<const mobs::LootDefinition>> decodeContentMobDrops(
    std::string_view text, const LootCatalogView& catalog, const std::map<std::uint32_t, ActorClass>& actorClasses)
{
    const auto root = yaml::Read(text);
    yaml::Fields(root, { "classes" });
    const auto classes = root["classes"];
    if (!classes || !classes.IsMap())
    {
        throw std::runtime_error("classes: expected YAML mapping");
    }
    std::map<std::uint32_t, std::shared_ptr<const mobs::LootDefinition>> result;
    for (const auto& entry : classes)
    {
        const auto        classId = entry.first.as<std::uint32_t>();
        const std::string locator = "classes." + std::to_string(classId);
        const auto        rows    = entry.second;
        if (!actorClasses.contains(classId))
        {
            throw std::runtime_error(locator + ": unknown actor class");
        }
        if (!rows.IsSequence() || rows.size() == 0)
        {
            throw std::runtime_error(locator + ": expected a nonempty drop list");
        }
        std::vector<mobs::LootDrop> drops;
        std::set<std::uint32_t>     items;
        for (std::size_t index = 0; index < rows.size(); ++index)
        {
            const auto        row        = rows[index];
            const std::string rowLocator = locator + "[" + std::to_string(index) + "]";
            std::int64_t      quantity{};
            double            chance{};
            std::string       symbol;
            try
            {
                yaml::Fields(row, { "item", "quantity", "chance" });
                quantity = yaml::Required<std::int64_t>(row, "quantity");
                chance   = yaml::Required<double>(row, "chance");
                symbol   = yaml::Required<std::string>(row, "item");
            }
            catch (const std::exception& error)
            {
                throw std::runtime_error(rowLocator + ": " + error.what());
            }
            if (quantity <= 0 || static_cast<std::uint64_t>(quantity) > std::numeric_limits<std::uint32_t>::max() ||
                !std::isfinite(chance) || chance <= 0.0 || chance > 100.0)
            {
                throw std::runtime_error(rowLocator + ": expected a positive quantity and a percent chance in (0, 100]");
            }
            const auto itemId = resolveItem(symbol, rowLocator + ".item " + symbol, catalog);
            if (!items.insert(itemId).second)
            {
                throw std::runtime_error(rowLocator + ": duplicate item " + symbol);
            }
            drops.push_back({ itemId, static_cast<std::uint32_t>(quantity), chance, 0U });
        }
        if (!result.emplace(classId, std::make_shared<const mobs::LootDefinition>(mobs::LootDefinition{ std::move(drops) })).second)
        {
            throw std::runtime_error(locator + ": duplicate actor class");
        }
    }
    return result;
}

Population loadPopulationFilesImpl(const std::filesystem::path& root, const LootCatalogView* catalog)
{
    Population result;
    const auto poolPath = root / "mob_pools.yaml";
    try
    {
        result.pools = pools::Dataset::Decode(ReadFile(poolPath));
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(poolPath.generic_string() + ": " + error.what());
    }
    std::set<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(root / "zones"))
    {
        const auto path = entry.path() / "mobs.yaml";
        if (entry.is_directory() && std::filesystem::is_regular_file(path))
        {
            paths.insert(path);
        }
    }
    std::set<std::uint32_t> zoneIds;
    for (const auto& path : paths)
    {
        try
        {
            auto zone = mobs::Dataset::Decode(ReadFile(path));
            if (!zoneIds.insert(zone.zoneId).second)
            {
                throw std::runtime_error("duplicate population zone");
            }
            for (auto& [name, definition] : zone.templates)
            {
                if (!result.pools.contains(definition.pool))
                {
                    throw std::runtime_error("unknown pool in template " + name);
                }
                if (catalog != nullptr)
                {
                    resolveLoot(definition, *catalog);
                }
            }
            result.zones.push_back(std::move(zone));
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(path.generic_string() + ": " + error.what());
        }
    }
    if (result.zones.empty())
    {
        throw std::runtime_error("no population zone files under " + root.generic_string());
    }
    return result;
}

} // namespace

Population LoadPopulationFiles(const std::filesystem::path& root)
{
    return loadPopulationFilesImpl(root, nullptr);
}

Population LoadMobPopulation(std::span<const MapLuaItemEntry> itemCatalog, const std::filesystem::path& root)
{
    const auto pinPath = root / "enums/item.yaml";
    yaml::Node pins;
    try
    {
        const auto document = yaml::Read(ReadFile(pinPath));
        pins                = document["values"];
        if (!pins.IsMap())
        {
            throw std::runtime_error("values: expected native item pin mapping");
        }
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(pinPath.generic_string() + ": " + error.what());
    }
    const LootCatalogView catalog{ pins, pinPath, itemCatalog };
    Population            result  = loadPopulationFilesImpl(root, &catalog);
    const auto            classes = db::PreparedStmt(
        "SELECT id, class_path, property_flags, display_name_id, event_conditions FROM actor_class ORDER BY id");
    if (!classes)
    {
        throw std::runtime_error("population actor_class query failed");
    }
    while (classes->Next())
    {
        const auto text = [&](const char* name)
        {
            return classes->IsNull(name) ? std::string{} : classes->Get<std::string>(name);
        };
        const auto number = [&](const char* name)
        {
            return classes->IsNull(name) ? 0U : classes->Get<std::uint32_t>(name);
        };
        result.actorClasses.emplace(classes->Get<std::uint32_t>("id"), ActorClass{ text("class_path"), number("property_flags"), number("display_name_id"), text("event_conditions") });
    }
    const auto races = db::PreparedStmt(
        "SELECT mob_race_id, fire, ice, wind, earth, lightning, water, element FROM mob_races ORDER BY mob_race_id");
    if (!races)
    {
        throw std::runtime_error("population mob_races query failed");
    }
    std::set<std::uint32_t>                  raceIds;
    std::map<std::uint32_t, MobRaceAffinity> loadedAffinities;
    while (races->Next())
    {
        const auto raceId = races->Get<std::uint32_t>("mob_race_id");
        raceIds.insert(raceId);
        MobRaceAffinity                  affinity;
        const std::array<const char*, 6> elements{ "fire", "ice", "wind", "earth", "lightning", "water" };
        for (std::size_t index = 0; index < elements.size(); ++index)
        {
            affinity.multipliers[index] = std::max(0.0, 1.0 + races->Get<double>(elements[index]) / 100.0);
        }
        affinity.element = races->Get<std::uint8_t>("element");
        loadedAffinities.emplace(raceId, affinity);
    }
    for (const auto& [name, pool] : result.pools)
    {
        if (!result.actorClasses.contains(pool.actorClassId) ||
            (pool.mobRaceId && !raceIds.contains(*pool.mobRaceId)))
        {
            throw std::runtime_error("unknown actor class or race in pool " + name);
        }
    }
    const auto dropsPath = root / "content_mob_drops.yaml";
    try
    {
        result.contentMobDrops = decodeContentMobDrops(ReadFile(dropsPath), catalog, result.actorClasses);
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(dropsPath.generic_string() + ": " + error.what());
    }
    const auto    partsPath = root / "mob_race_parts.yaml";
    RacePartMasks partMasks;
    try
    {
        partMasks = DecodeRacePartMasks(ReadFile(partsPath));
        for (const auto& entry : partMasks)
        {
            if (!raceIds.contains(entry.first))
            {
                throw std::runtime_error("unknown race " + std::to_string(entry.first));
            }
        }
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(partsPath.generic_string() + ": " + error.what());
    }
    const auto   rulesPath = root / "mob_part_rules.yaml";
    MobPartRules partRules;
    try
    {
        partRules = DecodeMobPartRules(ReadFile(rulesPath));
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(rulesPath.generic_string() + ": " + error.what());
    }
    const auto    speedsPath = root / "monster_speeds.yaml";
    MonsterSpeeds speeds;
    try
    {
        speeds = DecodeMonsterSpeeds(ReadFile(speedsPath));
        for (const auto& entry : speeds)
        {
            if (!result.actorClasses.contains(entry.first))
            {
                throw std::runtime_error("unknown actor class " + std::to_string(entry.first));
            }
        }
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(speedsPath.generic_string() + ": " + error.what());
    }
    SetMonsterSpeeds(std::move(speeds));
    SetMobPartRules(std::move(partRules));
    SetRacePartMasks(std::move(partMasks));
    raceAffinities = std::move(loadedAffinities);
    return result;
}

MobRaceAffinity FindMobRaceAffinity(const std::uint32_t raceId)
{
    const auto found = raceAffinities.find(raceId);
    return found == raceAffinities.end() ? MobRaceAffinity{} : found->second;
}

fishing_catalog::Records LoadFishingCatalog(const std::filesystem::path& path)
{
    try
    {
        return fishing_catalog::Dataset::Decode(ReadFile(path));
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(path.generic_string() + ": " + error.what());
    }
}

gathering_catalog::Records LoadGatheringCatalog(const std::filesystem::path& path)
{
    try
    {
        return gathering_catalog::Dataset::Decode(ReadFile(path));
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(path.generic_string() + ": " + error.what());
    }
}

std::vector<guildleves::Record> LoadGuildlevePlacementFiles(
    const std::filesystem::path& root)
{
    if (!std::filesystem::is_directory(root))
    {
        throw std::runtime_error("required Guildleve placement directory missing: " + root.generic_string());
    }
    std::set<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
    {
        if (entry.is_regular_file() && entry.path().extension() == ".yaml")
        {
            paths.insert(entry.path());
        }
    }
    if (paths.empty())
    {
        throw std::runtime_error("no Guildleve placement files under " + root.generic_string());
    }
    std::set<std::uint32_t>         ids;
    std::vector<guildleves::Record> result;
    for (const auto& path : paths)
    {
        try
        {
            auto placement = guildleves::Decode(ReadFile(path));
            if (path.stem().string() != std::to_string(placement.guildleveId))
            {
                throw std::runtime_error("filename does not match guildleve_id " + std::to_string(placement.guildleveId));
            }
            if (!ids.insert(placement.guildleveId).second)
            {
                throw std::runtime_error("duplicate guildleve_id " + std::to_string(placement.guildleveId));
            }
            result.push_back({ path.generic_string(), std::move(placement) });
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(path.generic_string() + ": " + error.what());
        }
    }
    return result;
}

std::string ResolveClassPath(const pools::Pool& pool, const ActorClass& actorClass)
{
    return actorClass.classPath.empty() ? pool.clientClassPath : actorClass.classPath;
}

std::vector<pools::Modifier> EffectiveModifiers(const pools::Pool& pool, const mobs::Spawn& spawn)
{
    std::vector<pools::Modifier> result = pool.modifiers;
    for (const pools::Modifier& row : spawn.modifiers)
    {
        const auto same = std::find_if(result.begin(), result.end(), [&row](const pools::Modifier& entry)
                                       {
                                           return entry.id == row.id && entry.isMobModifier == row.isMobModifier;
                                       });
        if (same != result.end())
        {
            *same = row;
        }
        else
        {
            result.push_back(row);
        }
    }
    return result;
}

} // namespace bahamut::map::data
