#include "dataset.h"
#include "yaml.h"
#include "yaml_parser.h"

#include <cmath>
#include <set>

namespace bahamut::map::data::pools
{
namespace
{

// detection_type combines the six flags in bits 0-5.
constexpr std::uint8_t kDetectionTypeMask = 0x3FU;

Pool readPool(const yaml::Node& node)
{
    yaml::Fields(node, { "id", "actor_class_id", "mob_race_id", "current_job", "combat_skill", "combat_delay", "combat_dmg_mult", "aggro_type", "immunity", "link_type", "spell_list_id", "skill_list_id", "client_class_path", "hp_override", "mp_override", "strength_override", "vitality_override", "dexterity_override", "intelligence_override", "mind_override", "piety_override", "attack_override", "accuracy_override", "defense_override", "evasion_override", "is_hostile", "is_notorious", "hp_per_mille", "potencial", "detection_type", "detection_range", "modifiers" });
    // combat_skill and link_type are reference columns: type-checked, never read.
    static_cast<void>(yaml::Value<std::uint32_t>(node, "combat_skill", 1));
    static_cast<void>(yaml::Value<std::uint32_t>(node, "link_type", 0));
    Pool result;
    result.id           = yaml::Value<std::uint32_t>(node, "id", 0);
    result.actorClassId = yaml::Value<std::uint32_t>(node, "actor_class_id", 0);
    if (node["mob_race_id"] && !node["mob_race_id"].IsNull())
    {
        result.mobRaceId = yaml::Required<std::uint32_t>(node, "mob_race_id");
    }
    result.currentJob      = yaml::Value<std::uint32_t>(node, "current_job", 0);
    result.combatDelay     = yaml::Value<std::uint32_t>(node, "combat_delay", 0);
    result.combatDmgMult   = yaml::Value<double>(node, "combat_dmg_mult", 1);
    result.aggroType       = yaml::Value<std::uint8_t>(node, "aggro_type", 0);
    result.immunity        = yaml::Value<std::uint32_t>(node, "immunity", 0);
    result.spellListId     = yaml::Value<std::uint32_t>(node, "spell_list_id", 0);
    result.skillListId     = yaml::Value<std::uint32_t>(node, "skill_list_id", 0);
    result.clientClassPath = yaml::Value<std::string>(node, "client_class_path", {});
    if (node["hp_override"] && !node["hp_override"].IsNull())
    {
        result.hpOverride = yaml::Required<std::uint32_t>(node, "hp_override");
    }
    if (node["mp_override"] && !node["mp_override"].IsNull())
    {
        result.mpOverride = yaml::Required<std::uint32_t>(node, "mp_override");
    }
    if (node["strength_override"] && !node["strength_override"].IsNull())
    {
        result.strengthOverride = yaml::Required<std::uint32_t>(node, "strength_override");
    }
    if (node["vitality_override"] && !node["vitality_override"].IsNull())
    {
        result.vitalityOverride = yaml::Required<std::uint32_t>(node, "vitality_override");
    }
    if (node["dexterity_override"] && !node["dexterity_override"].IsNull())
    {
        result.dexterityOverride = yaml::Required<std::uint32_t>(node, "dexterity_override");
    }
    if (node["intelligence_override"] && !node["intelligence_override"].IsNull())
    {
        result.intelligenceOverride = yaml::Required<std::uint32_t>(node, "intelligence_override");
    }
    if (node["mind_override"] && !node["mind_override"].IsNull())
    {
        result.mindOverride = yaml::Required<std::uint32_t>(node, "mind_override");
    }
    if (node["piety_override"] && !node["piety_override"].IsNull())
    {
        result.pietyOverride = yaml::Required<std::uint32_t>(node, "piety_override");
    }
    if (node["attack_override"] && !node["attack_override"].IsNull())
    {
        result.attackOverride = yaml::Required<std::uint32_t>(node, "attack_override");
    }
    if (node["accuracy_override"] && !node["accuracy_override"].IsNull())
    {
        result.accuracyOverride = yaml::Required<std::uint32_t>(node, "accuracy_override");
    }
    if (node["defense_override"] && !node["defense_override"].IsNull())
    {
        result.defenseOverride = yaml::Required<std::uint32_t>(node, "defense_override");
    }
    if (node["evasion_override"] && !node["evasion_override"].IsNull())
    {
        result.evasionOverride = yaml::Required<std::uint32_t>(node, "evasion_override");
    }
    result.isHostile   = yaml::Value<bool>(node, "is_hostile", true);
    result.isNotorious = yaml::Value<bool>(node, "is_notorious", false);
    result.hpPerMille  = yaml::Value<bool>(node, "hp_per_mille", false);
    if (node["potencial"] && !node["potencial"].IsNull())
    {
        result.potencial = yaml::Required<float>(node, "potencial");
    }
    result.detectionType  = yaml::Value<std::uint8_t>(node, "detection_type", 0);
    result.detectionRange = yaml::Value<std::uint16_t>(node, "detection_range", 0);
    result.modifiers      = wire::ReadModifiers(node["modifiers"]);
    return result;
}

} // namespace

Dataset::Records Dataset::Decode(std::string_view text)
{
    const auto root = yaml::Read(text);
    yaml::Fields(root, { "pools" });
    if (!root["pools"].IsMap() || root["pools"].size() == 0)
    {
        throw std::runtime_error("pools must be a nonempty mapping");
    }
    std::map<std::string, Pool> pools;
    for (const auto& entry : root["pools"])
    {
        const auto name = entry.first.as<std::string>();
        try
        {
            pools.emplace(name, readPool(entry.second));
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error("pool " + name + ": " + error.what());
        }
    }
    Records                 records;
    std::set<std::uint32_t> ids;
    for (auto& [name, record] : pools)
    {
        record.name = name;
        if (name.empty() || record.id == 0 || !ids.insert(record.id).second ||
            record.actorClassId == 0 || record.combatDelay == 0 || record.detectionType > kDetectionTypeMask ||
            !std::isfinite(record.combatDmgMult) || record.combatDmgMult < 0)
        {
            throw std::runtime_error("invalid or duplicate mob pool: " + name);
        }
        if (record.hpOverride && *record.hpOverride > 65535)
        {
            throw std::runtime_error("invalid hp_override: " + name);
        }
        if (record.mpOverride && *record.mpOverride > 65535)
        {
            throw std::runtime_error("invalid mp_override: " + name);
        }
        if (record.strengthOverride && *record.strengthOverride > 65535)
        {
            throw std::runtime_error("invalid strength_override: " + name);
        }
        if (record.vitalityOverride && *record.vitalityOverride > 65535)
        {
            throw std::runtime_error("invalid vitality_override: " + name);
        }
        if (record.dexterityOverride && *record.dexterityOverride > 65535)
        {
            throw std::runtime_error("invalid dexterity_override: " + name);
        }
        if (record.intelligenceOverride && *record.intelligenceOverride > 65535)
        {
            throw std::runtime_error("invalid intelligence_override: " + name);
        }
        if (record.mindOverride && *record.mindOverride > 65535)
        {
            throw std::runtime_error("invalid mind_override: " + name);
        }
        if (record.pietyOverride && *record.pietyOverride > 65535)
        {
            throw std::runtime_error("invalid piety_override: " + name);
        }
        if (record.attackOverride && *record.attackOverride > 65535)
        {
            throw std::runtime_error("invalid attack_override: " + name);
        }
        if (record.accuracyOverride && *record.accuracyOverride > 65535)
        {
            throw std::runtime_error("invalid accuracy_override: " + name);
        }
        if (record.defenseOverride && *record.defenseOverride > 65535)
        {
            throw std::runtime_error("invalid defense_override: " + name);
        }
        if (record.evasionOverride && *record.evasionOverride > 65535)
        {
            throw std::runtime_error("invalid evasion_override: " + name);
        }
        records.emplace(name, std::move(record));
    }
    return records;
}

} // namespace bahamut::map::data::pools
