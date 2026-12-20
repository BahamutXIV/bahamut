#include "dataset.h"
#include "data/datasets/mob_pools/yaml.h"
#include "yaml_parser.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <set>

namespace bahamut::map::data::mobs
{
namespace
{

Attributes readAttributes(const yaml::Node& node)
{
    yaml::Fields(node, { "private_area_name", "private_area_level", "spawn_type", "animation_id", "actor_state", "is_ambient", "no_exp", "spawn_start_hour", "spawn_end_hour", "spawn_weather", "respawn_time", "hp", "mp", "allegiance", "spell_id", "spell_damage", "spell_range", "cast_ms", "recast_ms", "cast_type", "despawn_on_condition_loss" });
    Attributes result;
    result.privateAreaName        = yaml::Value<std::string>(node, "private_area_name", {});
    result.privateAreaLevel       = yaml::Value<std::uint32_t>(node, "private_area_level", 0);
    result.spawnType              = yaml::Value<std::uint32_t>(node, "spawn_type", 0);
    result.animationId            = yaml::Value<std::uint32_t>(node, "animation_id", 0);
    result.actorState             = yaml::Value<std::uint32_t>(node, "actor_state", 0);
    result.isAmbient              = yaml::Value<bool>(node, "is_ambient", false);
    result.noExperience           = yaml::Value<bool>(node, "no_exp", false);
    result.spawnStartHour         = yaml::Value<std::uint8_t>(node, "spawn_start_hour", 0);
    result.spawnEndHour           = yaml::Value<std::uint8_t>(node, "spawn_end_hour", 0);
    result.spawnWeather           = yaml::Value<std::uint16_t>(node, "spawn_weather", 0);
    result.respawnTime            = yaml::Value<std::uint32_t>(node, "respawn_time", 0);
    result.hp                     = yaml::Value<std::uint32_t>(node, "hp", 0);
    result.mp                     = yaml::Value<std::uint32_t>(node, "mp", 0);
    result.allegiance             = yaml::Value<std::uint32_t>(node, "allegiance", 0);
    result.spellId                = yaml::Value<std::uint16_t>(node, "spell_id", 0);
    result.spellDamage            = yaml::Value<std::uint16_t>(node, "spell_damage", 0);
    result.spellRange             = yaml::Value<double>(node, "spell_range", 0);
    result.castMs                 = yaml::Value<std::uint32_t>(node, "cast_ms", 0);
    result.recastMs               = yaml::Value<std::uint32_t>(node, "recast_ms", 0);
    result.castType               = yaml::Value<std::uint8_t>(node, "cast_type", 0);
    result.despawnOnConditionLoss = yaml::Value<bool>(node, "despawn_on_condition_loss", true);
    return result;
}

template <typename T>
T readDropField(const yaml::Node& node, const char* field, std::size_t index)
{
    try
    {
        return yaml::Required<T>(node, field);
    }
    catch (const std::exception& error)
    {
        const auto value = node[field];
        throw std::runtime_error("loot.drops[" + std::to_string(index) + "]." + field +
                                 " value " + (value ? YAML::Dump(value) : "<missing>") + ": " + error.what());
    }
}

std::vector<AuthoredDrop> readLoot(const yaml::Node& node)
{
    try
    {
        yaml::Fields(node, { "drops" });
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(std::string("loot: ") + error.what());
    }
    const auto rows = node["drops"];
    if (!rows || !rows.IsSequence())
    {
        throw std::runtime_error("loot.drops: expected YAML sequence");
    }
    std::vector<AuthoredDrop> result;
    for (std::size_t index = 0; index < rows.size(); ++index)
    {
        const auto row = rows[index];
        try
        {
            yaml::Fields(row, { "item", "quantity", "chance", "required_part" });
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error("loot.drops[" + std::to_string(index) + "]: " + error.what());
        }
        AuthoredDrop drop;
        drop.item           = readDropField<std::string>(row, "item", index);
        const auto quantity = readDropField<std::int64_t>(row, "quantity", index);
        if (quantity <= 0 || static_cast<std::uint64_t>(quantity) > std::numeric_limits<std::uint32_t>::max())
        {
            throw std::runtime_error("loot.drops[" + std::to_string(index) + "].quantity value " +
                                     std::to_string(quantity) + ": expected positive uint32 integer");
        }
        drop.quantity             = static_cast<std::uint32_t>(quantity);
        drop.chancePercent        = readDropField<double>(row, "chance", index);
        const std::string locator = "loot.drops[" + std::to_string(index) + "].";
        if (drop.item.empty())
        {
            throw std::runtime_error(locator + "item: expected nonempty item symbol");
        }
        if (!std::isfinite(drop.chancePercent) || drop.chancePercent < 0.0 || drop.chancePercent > 100.0)
        {
            throw std::runtime_error(locator + "chance value " + std::to_string(drop.chancePercent) + ": expected finite percent in [0,100]");
        }
        if (row["required_part"])
        {
            const auto part = readDropField<std::int64_t>(row, "required_part", index);
            if (part < 0 || part > 8)
            {
                throw std::runtime_error(locator + "required_part value " + std::to_string(part) + ": expected integer in [0,8]");
            }
            drop.requiredPart = static_cast<std::uint8_t>(part);
        }
        result.push_back(std::move(drop));
    }
    return result;
}

Template readTemplate(const yaml::Node& node)
{
    yaml::Fields(node, { "id", "pool", "script", "attributes", "loot" });
    Template result;
    result.id         = yaml::Value<std::uint32_t>(node, "id", 0);
    result.pool       = yaml::Value<std::string>(node, "pool", {});
    result.script     = yaml::Value<std::string>(node, "script", {});
    result.attributes = readAttributes(node["attributes"]);
    if (node["loot"])
    {
        result.authoredDrops = readLoot(node["loot"]);
    }
    return result;
}

// The id, position and member are checked only after every row has been read.
struct SpawnRow
{
    Spawn                 record;
    std::array<double, 4> at{};
    std::int32_t          member{ -1 };
};

SpawnRow readSpawn(const yaml::Node& node)
{
    yaml::Fields(node, { "template", "script", "unique_id", "custom_display_name", "hp_override", "mp_override", "slot_key", "link_group", "roams", "member", "at", "level", "modifiers" });
    SpawnRow result;
    auto&    record          = result.record;
    record.templateName      = yaml::Value<std::string>(node, "template", {});
    record.script            = yaml::Value<std::string>(node, "script", {});
    record.uniqueId          = yaml::Value<std::string>(node, "unique_id", {});
    record.customDisplayName = yaml::Value<std::string>(node, "custom_display_name", {});
    record.hpOverride        = yaml::Value<std::uint16_t>(node, "hp_override", 0);
    record.mpOverride        = yaml::Value<std::uint16_t>(node, "mp_override", 0);
    record.slotKey           = yaml::Value<std::string>(node, "slot_key", {});
    record.linkGroup         = yaml::Value<std::string>(node, "link_group", {});
    record.roams             = yaml::Value<bool>(node, "roams", true);
    result.member            = yaml::Value<std::int32_t>(node, "member", -1);
    record.modifiers         = pools::wire::ReadModifiers(node["modifiers"]);
    const auto at            = yaml::Required<std::vector<double>>(node, "at");
    const auto level         = yaml::Required<std::vector<std::uint16_t>>(node, "level");
    if (at.size() != 4 || level.size() != 2)
    {
        throw std::runtime_error("spawn requires four coordinates and two level bounds");
    }
    std::copy(at.begin(), at.end(), result.at.begin());
    record.minLevel = level[0];
    record.maxLevel = level[1];
    return result;
}

// Positions use the same float representation as the client protocol.
float Coordinate(double value)
{
    if (!std::isfinite(value))
    {
        throw std::runtime_error("spawn coordinate is not finite");
    }
    const float projected = static_cast<float>(value);
    if (!std::isfinite(projected))
    {
        throw std::runtime_error("spawn coordinate exceeds the runtime range");
    }
    return projected;
}

} // namespace

Records Dataset::Decode(std::string_view text)
{
    const auto root = yaml::Read(text);
    yaml::Fields(root, { "templates", "spawns" });
    if (!root["templates"].IsMap() || !root["spawns"].IsMap() || root["spawns"].size() == 0)
    {
        throw std::runtime_error("mobs requires templates and spawns");
    }
    Records records;
    for (const auto& entry : root["templates"])
    {
        const std::string name = entry.first.as<std::string>();
        try
        {
            records.templates.emplace(name, readTemplate(entry.second));
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error("template " + name + ": " + error.what());
        }
    }
    std::map<std::uint32_t, SpawnRow> spawnRows;
    for (const auto& entry : root["spawns"])
    {
        const auto id = entry.first.as<std::uint32_t>();
        try
        {
            if (!spawnRows.emplace(id, readSpawn(entry.second)).second)
            {
                throw std::runtime_error("duplicate numeric spawn id");
            }
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error("spawn " + std::to_string(id) + ": " + error.what());
        }
    }
    std::set<std::uint32_t> ids;
    for (auto& [name, record] : records.templates)
    {
        record.name            = name;
        const auto& attributes = record.attributes;
        if (name.empty() || record.id == 0 || !ids.insert(record.id).second || record.pool.empty() ||
            attributes.spawnStartHour > 23 || attributes.spawnEndHour > 23 ||
            !std::isfinite(attributes.spellRange) || attributes.spellRange < 0)
        {
            throw std::runtime_error("invalid or duplicate mob template: " + name);
        }
        if (record.script.empty())
        {
            record.script = name;
        }
    }
    std::set<std::string>                          ambientAliases;
    std::map<std::string, std::set<std::uint32_t>> privateMembers;
    for (auto& [id, row] : spawnRows)
    {
        Spawn& record    = row.record;
        record.id        = id;
        record.position  = { Coordinate(row.at[0]), Coordinate(row.at[1]), Coordinate(row.at[2]), Coordinate(row.at[3]) };
        const auto owner = records.templates.find(record.templateName);
        if (id == 0 || owner == records.templates.end() || record.minLevel == 0 ||
            record.minLevel > record.maxLevel || record.maxLevel > 255 || record.uniqueId.empty() ||
            record.uniqueId.size() > 64 || record.customDisplayName.size() > 32 ||
            record.slotKey.size() > 64 || record.linkGroup.size() > 64)
        {
            throw std::runtime_error("invalid mob spawn: " + std::to_string(id));
        }
        const auto& attributes   = owner->second.attributes;
        const bool  privateSpawn = !attributes.isAmbient || !attributes.privateAreaName.empty();
        if (row.member >= 0)
        {
            // A scripted private spawn whose id leaves the member band names its own member.
            // The ambient instance path builds its member from the id alone.
            if (attributes.isAmbient || row.member >= 128)
            {
                throw std::runtime_error("invalid mob spawn member: " + std::to_string(id));
            }
            record.member = static_cast<std::uint32_t>(row.member);
        }
        else if (privateSpawn && id % 1000 >= 128)
        {
            throw std::runtime_error("private spawn exceeds actor member band: " + std::to_string(id));
        }
        // Members are unique per private area; non-ambient spawns outside any area share the empty key.
        if (privateSpawn &&
            !privateMembers[attributes.privateAreaName].insert(record.member.value_or(id % 1000)).second)
        {
            throw std::runtime_error("duplicate private spawn member: " + std::to_string(id));
        }
        if (attributes.isAmbient && !ambientAliases.insert(record.uniqueId).second)
        {
            throw std::runtime_error("duplicate ambient alias: " + record.uniqueId);
        }
        if (record.script.empty())
        {
            record.script = owner->second.script;
        }
        records.spawns.push_back(std::move(record));
    }
    const auto publicSpawn = std::find_if(records.spawns.begin(), records.spawns.end(), [&records](const Spawn& spawn)
                                          {
                                              return records.templates.at(spawn.templateName).attributes.privateAreaName.empty();
                                          });
    const auto zoneSpawn   = publicSpawn != records.spawns.end() ? publicSpawn : records.spawns.begin();
    records.zoneId         = zoneSpawn->id / 1000;
    VerifyZone(records, records.zoneId);
    return records;
}

void Dataset::VerifyZone(const Records& records, std::uint32_t zoneId)
{
    for (const auto& [name, entry] : records.templates)
    {
        if (entry.attributes.privateAreaName.empty() && entry.id / 1000 != zoneId)
        {
            throw std::runtime_error("template belongs to another zone: " + name);
        }
    }
    for (const auto& entry : records.spawns)
    {
        const auto owner = records.templates.find(entry.templateName);
        if (owner == records.templates.end() ||
            (owner->second.attributes.privateAreaName.empty() && entry.id / 1000 != zoneId))
        {
            throw std::runtime_error("spawn belongs to another zone: " + std::to_string(entry.id));
        }
    }
}

} // namespace bahamut::map::data::mobs
