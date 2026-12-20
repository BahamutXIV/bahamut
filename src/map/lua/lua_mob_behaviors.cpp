#include "lua/lua_mob_behaviors.h"

#include "ability.h"
#include "command/action_owner.h"
#include "weapon_skill.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

constexpr double kMaxUnsigned = 4294967295.0;

// Reads authored Lua values strictly: a wrong type, a fractional or negative
// count, or a misspelled field fails the whole declaration.
class Reader
{
public:
    [[nodiscard]] bool Ok() const noexcept
    {
        return error_.empty();
    }

    [[nodiscard]] const std::string& Error() const noexcept
    {
        return error_;
    }

    void Fail(const std::string& where, const std::string& message)
    {
        if (error_.empty())
        {
            error_ = where + ": " + message;
        }
    }

    [[nodiscard]] std::optional<sol::table> AsTable(const sol::object& object, const std::string& where)
    {
        if (object.get_type() != sol::type::table)
        {
            Fail(where, "must be a table");
            return std::nullopt;
        }
        return object.as<sol::table>();
    }

    [[nodiscard]] std::optional<sol::table> SubTable(
        const sol::table& table, const char* name, const std::string& where, const bool required)
    {
        const sol::object object = table.raw_get<sol::object>(name);
        if (object.get_type() == sol::type::nil)
        {
            if (required)
            {
                Fail(where, std::string("missing ") + name);
            }
            return std::nullopt;
        }
        return AsTable(object, where + "." + name);
    }

    void OnlyKeys(const sol::table& table, std::initializer_list<std::string_view> allowed, const std::string& where)
    {
        for (const auto& entry : table)
        {
            if (entry.first.get_type() != sol::type::string)
            {
                Fail(where, "field names must be strings");
                return;
            }
            const std::string key = entry.first.as<std::string>();
            if (std::find(allowed.begin(), allowed.end(), std::string_view(key)) == allowed.end())
            {
                Fail(where, "unknown field " + key);
                return;
            }
        }
    }

    [[nodiscard]] std::optional<std::uint32_t> Unsigned(
        const sol::table& table, const char* name, const std::string& where, const bool required)
    {
        const sol::object object = table.raw_get<sol::object>(name);
        if (object.get_type() == sol::type::nil)
        {
            if (required)
            {
                Fail(where, std::string("missing ") + name);
            }
            return std::nullopt;
        }
        return UnsignedValue(object, where + "." + name);
    }

    [[nodiscard]] std::optional<std::uint32_t> UnsignedValue(const sol::object& object, const std::string& where)
    {
        if (object.get_type() != sol::type::number)
        {
            Fail(where, "must be a number");
            return std::nullopt;
        }
        const double value = object.as<double>();
        if (!std::isfinite(value) || value < 0.0 || value > kMaxUnsigned || std::trunc(value) != value)
        {
            Fail(where, "must be an unsigned integer");
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(value);
    }

    [[nodiscard]] std::optional<double> Positive(
        const sol::table& table, const char* name, const std::string& where, const bool required)
    {
        const sol::object object = table.raw_get<sol::object>(name);
        if (object.get_type() == sol::type::nil)
        {
            if (required)
            {
                Fail(where, std::string("missing ") + name);
            }
            return std::nullopt;
        }
        if (object.get_type() != sol::type::number)
        {
            Fail(where + "." + name, "must be a number");
            return std::nullopt;
        }
        const double value = object.as<double>();
        if (!std::isfinite(value) || value <= 0.0)
        {
            Fail(where + "." + name, "must be a positive number");
            return std::nullopt;
        }
        return value;
    }

    [[nodiscard]] std::optional<bool> Boolean(
        const sol::table& table, const char* name, const std::string& where)
    {
        const sol::object object = table.raw_get<sol::object>(name);
        if (object.get_type() == sol::type::nil)
        {
            return std::nullopt;
        }
        if (object.get_type() != sol::type::boolean)
        {
            Fail(where + "." + name, "must be a boolean");
            return std::nullopt;
        }
        return object.as<bool>();
    }

    [[nodiscard]] std::optional<std::string> String(
        const sol::table& table, const char* name, const std::string& where, const bool required)
    {
        const sol::object object = table.raw_get<sol::object>(name);
        if (object.get_type() == sol::type::nil)
        {
            if (required)
            {
                Fail(where, std::string("missing ") + name);
            }
            return std::nullopt;
        }
        if (object.get_type() != sol::type::string)
        {
            Fail(where + "." + name, "must be a string");
            return std::nullopt;
        }
        std::string value = object.as<std::string>();
        if (value.empty() || value.find('\0') != std::string::npos)
        {
            Fail(where + "." + name, "must be a non-empty string");
            return std::nullopt;
        }
        return value;
    }

    // Visits the items of a gap-free list in order.
    template <typename Visitor>
    void List(const sol::table& table, const std::string& where, Visitor&& visit)
    {
        std::size_t count = 0U;
        for (const auto& entry : table)
        {
            if (entry.first.get_type() != sol::type::number)
            {
                Fail(where, "must be a list");
                return;
            }
            ++count;
        }
        for (std::size_t index = 1U; index <= count && Ok(); ++index)
        {
            const sol::object item      = table.raw_get<sol::object>(static_cast<int>(index));
            const std::string itemWhere = where + "[" + std::to_string(index) + "]";
            if (item.get_type() == sol::type::nil)
            {
                Fail(where, "must be a list without gaps");
                return;
            }
            visit(item, itemWhere);
        }
    }

private:
    std::string error_;
};

[[nodiscard]] std::optional<MobBehaviorSelection> DecodeSelection(
    Reader& reader, const sol::object& object, const std::string& where)
{
    const auto table = reader.AsTable(object, where);
    if (!table)
    {
        return std::nullopt;
    }
    reader.OnlyKeys(*table, { "checkMs", "minTp", "chance" }, where);
    const auto checkMs = reader.Unsigned(*table, "checkMs", where, true);
    const auto minTp   = reader.Unsigned(*table, "minTp", where, true);
    const auto chance  = reader.Positive(*table, "chance", where, true);
    if (!reader.Ok())
    {
        return std::nullopt;
    }
    if (*chance > 1.0 || *checkMs == 0U)
    {
        reader.Fail(where, "chance must be at most 1 and checkMs above 0");
        return std::nullopt;
    }
    return MobBehaviorSelection{ *checkMs, *minTp, *chance };
}

[[nodiscard]] std::optional<MobBehaviorCohort> DecodeCohort(
    Reader& reader, const sol::table& behavior, const std::string& where)
{
    const auto table = reader.SubTable(behavior, "cohort", where, true);
    if (!table)
    {
        return std::nullopt;
    }
    const std::string cohortWhere = where + ".cohort";
    reader.OnlyKeys(*table, { "pool", "class", "job", "skillList", "zone", "levels", "spellList", "caster" }, cohortWhere);
    MobBehaviorCohort cohort;
    const auto        pool      = reader.Unsigned(*table, "pool", cohortWhere, true);
    const auto        classId   = reader.Unsigned(*table, "class", cohortWhere, true);
    const auto        job       = reader.Unsigned(*table, "job", cohortWhere, true);
    const auto        skillList = reader.Unsigned(*table, "skillList", cohortWhere, true);
    const auto        zone      = reader.Unsigned(*table, "zone", cohortWhere, true);
    cohort.spellListId          = reader.Unsigned(*table, "spellList", cohortWhere, false);
    cohort.caster               = reader.Boolean(*table, "caster", cohortWhere);
    const auto levels           = reader.SubTable(*table, "levels", cohortWhere, true);
    if (!reader.Ok())
    {
        return std::nullopt;
    }
    std::vector<std::uint32_t> bounds;
    reader.List(*levels, cohortWhere + ".levels", [&](const sol::object& item, const std::string& itemWhere)
                {
                    if (const auto value = reader.UnsignedValue(item, itemWhere))
                    {
                        bounds.push_back(*value);
                    }
                });
    if (!reader.Ok())
    {
        return std::nullopt;
    }
    if (bounds.size() != 2U || bounds[0] == 0U || bounds[0] > bounds[1])
    {
        reader.Fail(cohortWhere + ".levels", "must be { min, max } with 1 <= min <= max");
        return std::nullopt;
    }
    cohort.poolId      = *pool;
    cohort.classId     = *classId;
    cohort.job         = *job;
    cohort.skillListId = *skillList;
    cohort.zoneId      = *zone;
    cohort.minLevel    = bounds[0];
    cohort.maxLevel    = bounds[1];
    return cohort;
}

[[nodiscard]] std::optional<MobBehaviorCommand> DecodeCommand(
    Reader& reader, const sol::object& object, const std::string& where, const bool drawInDeclared)
{
    const auto table = reader.AsTable(object, where);
    if (!table)
    {
        return std::nullopt;
    }
    reader.OnlyKeys(
        *table,
        { "id", "target", "queuedOrigin", "faceTarget", "drawIn", "reportsOutcome", "actionHitNumber", "script", "leaf", "area", "recastReduction" },
        where);
    MobBehaviorCommand command;
    const auto         id = reader.Unsigned(*table, "id", where, true);
    if (!reader.Ok())
    {
        return std::nullopt;
    }
    command.id = *id;
    switch (FindActionOwner(command.id))
    {
        case ActionOwner::Ability:
        case ActionOwner::WeaponSkill:
        case ActionOwner::MobSkill:
            break;
        default:
            reader.Fail(where, "command " + std::to_string(command.id) + " is not a known ability, weapon skill or mob skill");
            return std::nullopt;
    }
    if (const auto target = reader.String(*table, "target", where, false))
    {
        if (*target == "self")
        {
            command.target = MobBehaviorTarget::Self;
        }
        else if (*target != "hostile")
        {
            reader.Fail(where + ".target", "must be hostile or self");
        }
    }
    command.queuedOrigin    = reader.Boolean(*table, "queuedOrigin", where).value_or(false);
    command.faceTarget      = reader.Boolean(*table, "faceTarget", where).value_or(false);
    command.drawIn          = reader.Boolean(*table, "drawIn", where).value_or(false);
    command.reportsOutcome  = reader.Boolean(*table, "reportsOutcome", where).value_or(false);
    command.actionHitNumber = reader.Boolean(*table, "actionHitNumber", where).value_or(false);
    command.script          = reader.String(*table, "script", where, false).value_or(std::string{});
    if (command.drawIn && !drawInDeclared)
    {
        reader.Fail(where + ".drawIn", "needs the behavior's drawInImmunity");
    }
    if (const auto leaf = reader.String(*table, "leaf", where, false))
    {
        if (*leaf == "gigantoadBehavior")
        {
            command.leafFlag = MobBehaviorLeafFlag::GigantoadBehavior;
        }
        else if (*leaf == "gladiatorStatus")
        {
            command.leafFlag = MobBehaviorLeafFlag::GladiatorStatus;
        }
        else
        {
            reader.Fail(where + ".leaf", "must be gigantoadBehavior or gladiatorStatus");
        }
    }
    if (const auto area = reader.SubTable(*table, "area", where, false))
    {
        const std::string areaWhere = where + ".area";
        reader.OnlyKeys(*area, { "shape", "radius" }, areaWhere);
        const auto shape  = reader.String(*area, "shape", areaWhere, true);
        const auto radius = reader.Positive(*area, "radius", areaWhere, false);
        if (reader.Ok())
        {
            if (*shape == "radialCone" && radius.has_value())
            {
                command.area = { MobBehaviorAreaShape::RadialCone, *radius };
            }
            else if (*shape == "targetCircle" && radius.has_value())
            {
                command.area = { MobBehaviorAreaShape::TargetCircle, *radius };
            }
            else if (*shape == "catalogCone" && !radius.has_value())
            {
                command.area = { MobBehaviorAreaShape::CatalogCone, 0.0 };
            }
            else
            {
                reader.Fail(areaWhere, "shape must be radialCone or targetCircle with a radius, or catalogCone without one");
            }
        }
    }
    if (const auto reduction = reader.SubTable(*table, "recastReduction", where, false))
    {
        const std::string reductionWhere = where + ".recastReduction";
        reader.OnlyKeys(*reduction, { "trait", "ms" }, reductionWhere);
        const auto trait = reader.Unsigned(*reduction, "trait", reductionWhere, true);
        const auto ms    = reader.Unsigned(*reduction, "ms", reductionWhere, true);
        if (reader.Ok())
        {
            command.recastReduction = MobBehaviorRecastReduction{ *trait, *ms };
        }
    }
    if (!reader.Ok())
    {
        return std::nullopt;
    }
    return command;
}

[[nodiscard]] std::optional<MobBehavior> DecodeBehavior(
    Reader& reader, const std::string& name, const sol::object& object, const MobBehaviorSelection& ordinary)
{
    const std::string where = "bahamut.mobBehaviors.behaviors." + name;
    const auto        table = reader.AsTable(object, where);
    if (!table)
    {
        return std::nullopt;
    }
    reader.OnlyKeys(
        *table,
        { "cohort", "selection", "commands", "spells", "statusResistance", "preventedBy", "hitDirection", "exposesStatuses", "drawInImmunity", "casting", "tierStatus" },
        where);
    MobBehavior behavior;
    behavior.name = name;
    if (const auto cohort = DecodeCohort(reader, *table, where))
    {
        behavior.cohort = *cohort;
    }
    behavior.selection = ordinary;
    if (const sol::object own = table->raw_get<sol::object>("selection"); own.get_type() != sol::type::nil)
    {
        if (const auto selection = DecodeSelection(reader, own, where + ".selection"))
        {
            behavior.selection = *selection;
        }
    }
    behavior.drawInImmunityModifier = reader.Unsigned(*table, "drawInImmunity", where, false);
    behavior.hitDirection           = reader.Boolean(*table, "hitDirection", where).value_or(false);
    behavior.exposesStatuses        = reader.Boolean(*table, "exposesStatuses", where).value_or(false);
    if (const auto prevention = reader.String(*table, "preventedBy", where, false))
    {
        if (*prevention == "commandType")
        {
            behavior.prevention = MobBehaviorPrevention::CommandType;
        }
        else if (*prevention == "ability")
        {
            behavior.prevention = MobBehaviorPrevention::Ability;
        }
        else
        {
            reader.Fail(where + ".preventedBy", "must be commandType or ability");
        }
    }
    if (!reader.Ok())
    {
        return std::nullopt;
    }

    const auto commands = reader.SubTable(*table, "commands", where, true);
    if (!commands)
    {
        return std::nullopt;
    }
    std::set<std::uint32_t> seen;
    reader.List(*commands, where + ".commands", [&](const sol::object& item, const std::string& itemWhere)
                {
                    if (auto command = DecodeCommand(reader, item, itemWhere, behavior.drawInImmunityModifier.has_value()))
                    {
                        if (!seen.insert(command->id).second)
                        {
                            reader.Fail(itemWhere, "command " + std::to_string(command->id) + " is declared twice");
                            return;
                        }
                        behavior.commands.push_back(std::move(*command));
                    }
                });

    if (const auto spells = reader.SubTable(*table, "spells", where, false))
    {
        reader.List(*spells, where + ".spells", [&](const sol::object& item, const std::string& itemWhere)
                    {
                        const auto id = reader.UnsignedValue(item, itemWhere);
                        if (!id)
                        {
                            return;
                        }
                        if (FindActionOwner(*id) != ActionOwner::Spell)
                        {
                            reader.Fail(itemWhere, "spell " + std::to_string(*id) + " is not a known spell");
                            return;
                        }
                        if (behavior.HasSpell(*id))
                        {
                            reader.Fail(itemWhere, "spell " + std::to_string(*id) + " is declared twice");
                            return;
                        }
                        behavior.spells.push_back(*id);
                    });
        if (reader.Ok() && !behavior.spells.empty() && !behavior.cohort.spellListId.has_value())
        {
            reader.Fail(where + ".spells", "need cohort.spellList");
        }
    }

    if (const auto resistances = reader.SubTable(*table, "statusResistance", where, false))
    {
        reader.List(*resistances, where + ".statusResistance", [&](const sol::object& item, const std::string& itemWhere)
                    {
                        const auto row = reader.AsTable(item, itemWhere);
                        if (!row)
                        {
                            return;
                        }
                        reader.OnlyKeys(*row, { "status", "resistance", "infliction" }, itemWhere);
                        const auto status     = reader.Unsigned(*row, "status", itemWhere, true);
                        const auto resistance = reader.Unsigned(*row, "resistance", itemWhere, true);
                        const auto infliction = reader.Unsigned(*row, "infliction", itemWhere, false);
                        if (reader.Ok())
                        {
                            behavior.statusResistances.push_back({ *status, *resistance, infliction.value_or(0U) });
                        }
                    });
    }

    if (const auto casting = reader.SubTable(*table, "casting", where, false))
    {
        const std::string castingWhere = where + ".casting";
        reader.OnlyKeys(*casting, { "intervalMs", "chance", "abilityDelayMs", "rangeBoost" }, castingWhere);
        const auto interval = reader.Unsigned(*casting, "intervalMs", castingWhere, true);
        const auto chance   = reader.Positive(*casting, "chance", castingWhere, true);
        const auto delay    = reader.Unsigned(*casting, "abilityDelayMs", castingWhere, true);
        const auto boost    = reader.SubTable(*casting, "rangeBoost", castingWhere, true);
        if (reader.Ok())
        {
            const std::string boostWhere = castingWhere + ".rangeBoost";
            reader.OnlyKeys(*boost, { "status", "scale" }, boostWhere);
            const auto status = reader.Unsigned(*boost, "status", boostWhere, true);
            const auto scale  = reader.Positive(*boost, "scale", boostWhere, true);
            if (reader.Ok())
            {
                if (*chance > 1.0)
                {
                    reader.Fail(castingWhere, "chance must be at most 1");
                }
                else
                {
                    behavior.casting = MobBehaviorCasting{ *interval, *chance, *delay, *status, *scale };
                }
            }
        }
    }

    if (const auto tier = reader.SubTable(*table, "tierStatus", where, false))
    {
        const std::string tierWhere = where + ".tierStatus";
        reader.OnlyKeys(*tier, { "command", "script", "status", "effectScript", "maxTier" }, tierWhere);
        const auto command = reader.Unsigned(*tier, "command", tierWhere, true);
        const auto script  = reader.String(*tier, "script", tierWhere, true);
        const auto status  = reader.Unsigned(*tier, "status", tierWhere, true);
        const auto effect  = reader.String(*tier, "effectScript", tierWhere, true);
        const auto maxTier = reader.Unsigned(*tier, "maxTier", tierWhere, true);
        if (reader.Ok())
        {
            if (behavior.FindCommand(*command) == nullptr || *maxTier == 0U || *maxTier > 255U)
            {
                reader.Fail(tierWhere, "command must be one of the behavior's commands and maxTier 1 to 255");
            }
            else
            {
                behavior.tierStatus = MobBehaviorTierStatus{ *command, *script, *status, *effect, *maxTier };
            }
        }
    }

    if (!reader.Ok())
    {
        return std::nullopt;
    }
    return behavior;
}

[[nodiscard]] std::optional<MobBehaviorCompanions> DecodeCompanions(Reader& reader, const sol::table& root)
{
    const std::string where = "bahamut.mobBehaviors.companions";
    const auto        table = reader.SubTable(root, "companions", "bahamut.mobBehaviors", true);
    if (!table)
    {
        return std::nullopt;
    }
    reader.OnlyKeys(*table, { "listBase", "presets" }, where);
    MobBehaviorCompanions companions;
    const auto            listBase = reader.Unsigned(*table, "listBase", where, true);
    const auto            presets  = reader.SubTable(*table, "presets", where, true);
    if (!reader.Ok())
    {
        return std::nullopt;
    }
    companions.listBase = *listBase;
    std::set<std::uint32_t> families;
    reader.List(*presets, where + ".presets", [&](const sol::object& item, const std::string& itemWhere)
                {
                    const auto row = reader.AsTable(item, itemWhere);
                    if (!row)
                    {
                        return;
                    }
                    reader.OnlyKeys(*row, { "weaponFamily", "class", "caster" }, itemWhere);
                    const auto family  = reader.Unsigned(*row, "weaponFamily", itemWhere, true);
                    const auto classId = reader.Unsigned(*row, "class", itemWhere, true);
                    const auto caster  = reader.Boolean(*row, "caster", itemWhere);
                    if (!reader.Ok())
                    {
                        return;
                    }
                    if (!families.insert(*family).second)
                    {
                        reader.Fail(itemWhere, "weapon family " + std::to_string(*family) + " is declared twice");
                        return;
                    }
                    companions.presets.push_back({ *family, *classId, caster.value_or(false) });
                });
    if (!reader.Ok())
    {
        return std::nullopt;
    }
    return companions;
}

} // namespace

MobBehaviorLoadResult ReadMobBehaviorCatalog(lua::LuaHost& host)
{
    MobBehaviorLoadResult result;
    Reader                reader;
    sol::state_view       state(host.RawState());
    const sol::object     bahamutObject = state["bahamut"];
    // A script root that declares no behaviors runs without them.
    if (bahamutObject.get_type() != sol::type::table ||
        bahamutObject.as<sol::table>().raw_get<sol::object>("mobBehaviors").get_type() == sol::type::lua_nil)
    {
        result.catalog = EmptyMobBehaviorCatalog();
        return result;
    }
    const auto root = reader.SubTable(bahamutObject.as<sol::table>(), "mobBehaviors", "bahamut", true);
    if (!root)
    {
        result.error = reader.Error();
        return result;
    }
    reader.OnlyKeys(*root, { "ordinarySelection", "behaviors", "companions" }, "bahamut.mobBehaviors");
    const auto                          behaviorsTable = reader.SubTable(*root, "behaviors", "bahamut.mobBehaviors", true);
    std::optional<MobBehaviorSelection> ordinary;
    if (reader.Ok())
    {
        ordinary = DecodeSelection(reader, root->raw_get<sol::object>("ordinarySelection"), "bahamut.mobBehaviors.ordinarySelection");
    }
    if (!reader.Ok())
    {
        result.error = reader.Error();
        return result;
    }
    std::vector<std::pair<std::string, sol::object>> entries;
    for (const auto& entry : *behaviorsTable)
    {
        if (entry.first.get_type() != sol::type::string)
        {
            reader.Fail("bahamut.mobBehaviors.behaviors", "behavior names must be strings");
            break;
        }
        entries.emplace_back(entry.first.as<std::string>(), entry.second);
    }
    std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right)
              {
                  return left.first < right.first;
              });
    std::vector<MobBehavior> behaviors;
    for (const auto& [name, object] : entries)
    {
        if (!reader.Ok())
        {
            break;
        }
        if (auto behavior = DecodeBehavior(reader, name, object, *ordinary))
        {
            behaviors.push_back(std::move(*behavior));
        }
    }
    if (reader.Ok() && behaviors.empty())
    {
        reader.Fail("bahamut.mobBehaviors.behaviors", "declares no behavior");
    }
    std::set<std::uint32_t> pools;
    std::set<std::uint32_t> commandIds;
    for (const MobBehavior& behavior : behaviors)
    {
        if (!reader.Ok())
        {
            break;
        }
        if (!pools.insert(behavior.cohort.poolId).second)
        {
            reader.Fail("bahamut.mobBehaviors.behaviors." + behavior.name, "pool " + std::to_string(behavior.cohort.poolId) + " belongs to another behavior");
            break;
        }
        for (const MobBehaviorCommand& command : behavior.commands)
        {
            if (!commandIds.insert(command.id).second)
            {
                reader.Fail("bahamut.mobBehaviors.behaviors." + behavior.name, "command " + std::to_string(command.id) + " belongs to another behavior");
                break;
            }
        }
    }
    std::optional<MobBehaviorCompanions> companions;
    if (reader.Ok())
    {
        companions = DecodeCompanions(reader, *root);
    }
    if (!reader.Ok())
    {
        result.error = reader.Error();
        return result;
    }
    result.catalog = std::make_shared<const MobBehaviorCatalog>(std::move(behaviors), std::move(*companions));
    return result;
}

std::string ValidateMobBehaviorPools(const MobBehaviorCatalog& catalog, const data::pools::Dataset::Records& pools)
{
    for (const MobBehavior& behavior : catalog.Behaviors())
    {
        const auto        found  = std::find_if(pools.begin(), pools.end(), [&behavior](const auto& entry)
                                                {
                                            return entry.second.id == behavior.cohort.poolId;
                                                });
        const std::string prefix = "mob behavior " + behavior.name + ": pool " + std::to_string(behavior.cohort.poolId);
        if (found == pools.end())
        {
            // A map without this pool row never spawns the cohort.
            continue;
        }
        const data::pools::Pool& pool = found->second;
        if (pool.actorClassId != behavior.cohort.classId || pool.currentJob != behavior.cohort.job ||
            pool.skillListId != behavior.cohort.skillListId ||
            (behavior.cohort.spellListId.has_value() && pool.spellListId != *behavior.cohort.spellListId))
        {
            return prefix + " disagrees with the cohort's class, job or lists";
        }
    }
    return {};
}

lua::LuaHostStatus ValidateMobBehaviors(lua::LuaHost& host, const data::pools::Dataset::Records& pools)
{
    const MobBehaviorLoadResult loaded = ReadMobBehaviorCatalog(host);
    if (!loaded.catalog)
    {
        return { lua::LuaHostError::MissingGlobal, lua::LuaScriptResolveError::None, loaded.error };
    }
    const std::string mismatch = ValidateMobBehaviorPools(*loaded.catalog, pools);
    if (!mismatch.empty())
    {
        return { lua::LuaHostError::ScriptCallFailed, lua::LuaScriptResolveError::None, mismatch };
    }
    for (const MobBehavior& behavior : loaded.catalog->Behaviors())
    {
        if (!behavior.tierStatus.has_value())
        {
            continue;
        }
        // A landed hit calls the effect's onHit; a missing script would fail every hit.
        const std::string& path       = behavior.tierStatus->effectScript;
        const auto         loadStatus = host.LoadScriptCached(path);
        if (!loadStatus.Succeeded() || !host.ResolveFunctionFromScriptCache(path, "onHit").valid())
        {
            return { lua::LuaHostError::ScriptCallFailed,
                     lua::LuaScriptResolveError::None,
                     "mob behavior " + behavior.name + ": tierStatus.effectScript " + path + " has no loadable onHit" };
        }
    }
    return {};
}

} // namespace bahamut::map
