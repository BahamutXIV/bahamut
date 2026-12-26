#include "lua_battle_command.h"

#include "battle/battle_command_registry.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace bahamut::map
{
namespace
{

// Fallback for commands without a registry script name.
// See docs/gameplay/combat-commands.md.
constexpr std::array<std::pair<BattleCommandType, std::string_view>, 4>
    kBattleCommandScripts = { {
        { BattleCommandType::AutoAttack, "actions/auto_attack" },
        { BattleCommandType::WeaponSkill, "actions/weaponskills/default" },
        { BattleCommandType::Magic, "actions/spells/default" },
        { BattleCommandType::Ability, "actions/abilities/default" },
    } };

// A 1-based Lua array, so ipairs walks it in dispatch order.
template <typename Values>
std::vector<bahamut::lua::LuaCallbackTableField> makeNumberListEntries(const Values& values)
{
    std::vector<bahamut::lua::LuaCallbackTableField> entries;
    entries.reserve(values.size());
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        entries.push_back(bahamut::lua::LuaCallbackTableField::NumberIndex(
            static_cast<std::int32_t>(index + 1U),
            static_cast<double>(values[index])));
    }
    return entries;
}

} // namespace

void LoadBattleCommandAoeOverride(bahamut::lua::LuaHost& host, BattleCommandSpec& spec)
{
    spec.aoeOverride.reset();
    if (spec.scriptName.empty())
    {
        return;
    }
    const auto invalid = [&spec](std::string_view reason)
    {
        throw std::runtime_error(spec.scriptName + ".lua: aoeOverride " + std::string(reason));
    };
    const auto loaded = host.LoadScriptCached(spec.scriptName);
    // An absent script declares no override; its command still fails when used.
    if (loaded.error == bahamut::lua::LuaHostError::ScriptResolveFailed &&
        loaded.resolveError == bahamut::lua::LuaScriptResolveError::NotFound)
    {
        return;
    }
    if (!loaded.Succeeded())
    {
        std::string reason = loaded.message;
        if (loaded.error == bahamut::lua::LuaHostError::ScriptResolveFailed)
        {
            reason = "script resolve error " + std::to_string(static_cast<int>(loaded.resolveError));
            if (!loaded.message.empty())
            {
                reason += ": " + loaded.message;
            }
        }
        throw std::runtime_error(spec.scriptName + ".lua: failed to load: " + reason);
    }
    const auto resolved = host.Resolver().ResolveScript(spec.scriptName);
    if (!resolved.Succeeded())
    {
        throw std::runtime_error(spec.scriptName + ".lua: failed to load: script resolve error " +
                                 std::to_string(static_cast<int>(resolved.error)));
    }
    auto path = resolved.relativePath;
    path.replace_extension();
    std::string key = path.generic_string();
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char value)
                   {
                       return static_cast<char>(std::tolower(value));
                   });
    sol::state_view   state(host.RawState());
    const sol::object cached = state["bahamut"]["scriptCache"]["_byScriptPath"][key];
    if (cached.get_type() != sol::type::table)
    {
        throw std::runtime_error(spec.scriptName + ".lua: failed to load: cached script must be a table");
    }
    const sol::table  script = cached.as<sol::table>();
    const sol::object field  = script.raw_get<sol::object>("aoeOverride");
    if (field.get_type() == sol::type::nil)
    {
        return;
    }
    if (field.get_type() != sol::type::table)
    {
        invalid("must be a table");
    }
    const sol::table table = field.as<sol::table>();
    for (const auto& [name, value] : table)
    {
        if (name.get_type() != sol::type::string)
        {
            invalid("has a non-string field name");
        }
        const auto member = name.as<std::string>();
        if (member != "trait" && member != "onCombo" && member != "shape" &&
            member != "origin" && member != "party" && member != "snapshot")
        {
            invalid("has unknown field " + member);
        }
    }
    const auto number = [&](const char* name, std::uint32_t maximum, bool optional = false)
    {
        const sol::object value = table.raw_get<sol::object>(name);
        if (optional && value.get_type() == sol::type::nil)
        {
            return 0U;
        }
        if (value.get_type() != sol::type::number)
        {
            invalid(std::string(name) + " must be an integer");
        }
        const double wide = value.as<double>();
        if (!std::isfinite(wide) || std::trunc(wide) != wide || wide < 0.0 || wide > maximum)
        {
            invalid(std::string(name) + " is out of range");
        }
        return static_cast<std::uint32_t>(wide);
    };
    const auto boolean = [&](const char* name, bool defaultValue = false)
    {
        const sol::object value = table.raw_get<sol::object>(name);
        if (value.get_type() == sol::type::nil)
        {
            return defaultValue;
        }
        if (value.get_type() != sol::type::boolean)
        {
            invalid(std::string(name) + " must be a boolean");
        }
        return value.as<bool>();
    };
    BattleAoeOverride rule;
    rule.requiredTrait   = number("trait", std::numeric_limits<std::uint32_t>::max(), true);
    rule.onCombo         = boolean("onCombo");
    rule.shape           = static_cast<std::uint8_t>(number("shape", 3U));
    rule.origin          = static_cast<std::uint8_t>(number("origin", 1U));
    const bool party     = boolean("party");
    rule.audience        = party ? BattleAoeTargetContext::Party : BattleAoeTargetContext::Default;
    rule.snapshotAtQueue = boolean("snapshot", true);
    if (rule.requiredTrait == 0U && !rule.onCombo)
    {
        invalid("requires a trait or combo condition");
    }
    if (party && (rule.shape != 1U || rule.origin != 1U))
    {
        invalid("party requires a caster-centered circle");
    }
    if ((rule.shape != 0U && spec.aoeRange == 0U) || !std::isfinite(spec.aoeMinRange) ||
        spec.aoeMinRange < 0.0F || spec.aoeMinRange > spec.aoeRange ||
        !std::isfinite(spec.aoeConeAngle) || spec.aoeConeAngle < 0.0F || spec.aoeConeAngle > 360.0F)
    {
        invalid("inherits invalid action AoE dimensions");
    }
    spec.aoeOverride = rule;
}

bahamut::lua::LuaCallbackArgument MakeBattleCommandTargetArgument(
    std::uint32_t                     targetActorId,
    const BattleCommandDispatchStats& stats)
{
    std::vector<bahamut::lua::LuaCallbackTableField> fields = {
        bahamut::lua::LuaCallbackTableField::Number(
            "actorId",
            static_cast<double>(targetActorId)),
        bahamut::lua::LuaCallbackTableField::Number(
            "mp",
            static_cast<double>(stats.targetMp)),
        bahamut::lua::LuaCallbackTableField::Number(
            "mpMax",
            static_cast<double>(stats.targetMpMax)),
        bahamut::lua::LuaCallbackTableField::Number(
            "tp",
            static_cast<double>(stats.targetTp)),
        bahamut::lua::LuaCallbackTableField::Number(
            "hp",
            static_cast<double>(stats.targetHp)),
        bahamut::lua::LuaCallbackTableField::Number(
            "hpMax",
            static_cast<double>(stats.targetHpMax)),
        bahamut::lua::LuaCallbackTableField::Table(
            "statusEffects",
            {},
            { bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
                  "addStatusEffect", static_cast<double>(targetActorId)),
              bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
                  "removeStatusEffect", static_cast<double>(targetActorId)) }),
    };
    if (stats.gladiatorStatus)
    {
        fields.push_back(bahamut::lua::LuaCallbackTableField::Table(
            "enmityContainer", {}, { bahamut::lua::LuaCallbackTableFunction::RecordCall("addBaseEnmity") }));
    }
    std::vector<bahamut::lua::LuaCallbackTableFunction> functions = {
        bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
            "setMP", static_cast<double>(targetActorId)),
        bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
            "setTP", static_cast<double>(targetActorId)),
    };

    return bahamut::lua::LuaCallbackArgument::Table(
        std::move(fields),
        std::move(functions));
}

bahamut::lua::LuaCallbackArgument MakeBattleCommandArgument(
    const BattleCommandRequest&       request,
    const BattleCommandDispatchStats& stats)
{
    std::vector<bahamut::lua::LuaCallbackTableField> fields = {
        bahamut::lua::LuaCallbackTableField::Number("gigantoadBehavior", stats.gigantoadBehavior ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number("gladiatorStatus", stats.gladiatorStatus ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number("targetFacingGazeSource", stats.targetFacingGazeSource ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number("targetHasSourceEnmity", stats.targetHasSourceEnmity ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number("targetIsAttackingSource", stats.targetIsAttackingSource ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceActorId",
            static_cast<double>(request.sourceActorId)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetActorId",
            static_cast<double>(request.targetActorId)),
        bahamut::lua::LuaCallbackTableField::Number(
            "commandType",
            static_cast<double>(ToRawBattleCommandType(request.commandType))),
        bahamut::lua::LuaCallbackTableField::Number(
            "commandId",
            static_cast<double>(request.commandId)),
        bahamut::lua::LuaCallbackTableField::Number(
            "queuedAt",
            static_cast<double>(request.queuedAt)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceAccuracy",
            static_cast<double>(stats.sourceAccuracy)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceAttackModifier",
            static_cast<double>(stats.sourceAttackModifier)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceIsNotorious",
            stats.sourceIsNotorious ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceForcedCritical",
            stats.sourceForcedCritical ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetForcedMiss",
            stats.targetForcedMiss ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceWeaponDamagePower",
            static_cast<double>(stats.sourceWeaponDamagePower)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetDefense",
            static_cast<double>(stats.targetDefense)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetEvasion",
            static_cast<double>(stats.targetEvasion)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetVitality",
            static_cast<double>(stats.targetVitality)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceCritRating",
            static_cast<double>(stats.sourceCritRating)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetCritEvasion",
            static_cast<double>(stats.targetCritEvasion)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceCritPower",
            static_cast<double>(stats.sourceCritPower)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetCritResilience",
            static_cast<double>(stats.targetCritResilience)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceLevel",
            static_cast<double>(stats.sourceLevel)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetLevel",
            static_cast<double>(stats.targetLevel)),
        bahamut::lua::LuaCallbackTableField::Number(
            "basePotency",
            static_cast<double>(stats.skillBasePotency)),
        bahamut::lua::LuaCallbackTableField::Number(
            "actionType",
            static_cast<double>(stats.skillActionType)),
        bahamut::lua::LuaCallbackTableField::Number(
            "actionProperty",
            static_cast<double>(stats.skillActionProperty)),
        bahamut::lua::LuaCallbackTableField::Number(
            "tpCost",
            static_cast<double>(stats.skillTpCost)),
        bahamut::lua::LuaCallbackTableField::Number(
            "mpCost",
            static_cast<double>(stats.skillMpCost)),
        bahamut::lua::LuaCallbackTableField::Number(
            "castTimeMs",
            static_cast<double>(stats.skillCastTimeMs)),
        bahamut::lua::LuaCallbackTableField::Number(
            "recastTimeMs",
            static_cast<double>(stats.skillRecastSeconds) * 1000.0),
        bahamut::lua::LuaCallbackTableField::Number(
            "statusId",
            static_cast<double>(stats.skillStatusId)),
        bahamut::lua::LuaCallbackTableField::Number(
            "statusDuration",
            static_cast<double>(stats.skillStatusDuration)),
        bahamut::lua::LuaCallbackTableField::Number(
            "statusChance",
            static_cast<double>(stats.skillStatusChance)),
        bahamut::lua::LuaCallbackTableField::Number("statusChanceModifier", stats.skillStatusChanceModifier),
        bahamut::lua::LuaCallbackTableField::Number("statusImmune", stats.skillStatusImmune ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number(
            "accuracyModifier",
            static_cast<double>(stats.skillAccuracyModifier)),
        bahamut::lua::LuaCallbackTableField::Number(
            "aoeType",
            static_cast<double>(stats.skillAoeType)),
        bahamut::lua::LuaCallbackTableField::Number(
            "aoeRange",
            static_cast<double>(stats.skillAoeRange)),
        bahamut::lua::LuaCallbackTableField::Number(
            "aoeMinRange",
            static_cast<double>(stats.skillAoeMinRange)),
        bahamut::lua::LuaCallbackTableField::Number(
            "aoeConeAngle",
            static_cast<double>(stats.skillAoeConeAngle)),
        bahamut::lua::LuaCallbackTableField::Number(
            "aoeRotateAngle",
            static_cast<double>(stats.skillAoeRotateAngle)),
        bahamut::lua::LuaCallbackTableField::Number(
            "aoeTarget",
            static_cast<double>(stats.skillAoeTarget)),
        bahamut::lua::LuaCallbackTableField::Number(
            "castType",
            static_cast<double>(stats.skillCastType)),
        bahamut::lua::LuaCallbackTableField::Number(
            "numHits",
            static_cast<double>(stats.skillNumHits)),
        bahamut::lua::LuaCallbackTableField::Number(
            "positionBonus",
            static_cast<double>(stats.skillPositionBonus)),
        bahamut::lua::LuaCallbackTableField::Number(
            "rangeWidth",
            static_cast<double>(stats.skillRangeWidth)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceIntelligence",
            static_cast<double>(stats.sourceIntelligence)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceStrength",
            static_cast<double>(stats.sourceStrength)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceAttack",
            static_cast<double>(stats.sourceAttack)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceDexterity",
            static_cast<double>(stats.sourceDexterity)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceClassId",
            static_cast<double>(stats.sourceClassId)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceVitality",
            static_cast<double>(stats.sourceVitality)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceMind",
            static_cast<double>(stats.sourceMind)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourcePiety",
            static_cast<double>(stats.sourcePiety)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetClassId",
            static_cast<double>(stats.targetClassId)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetDexterity",
            static_cast<double>(stats.targetDexterity)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceWeaponDelayMs",
            static_cast<double>(stats.sourceWeaponDelayMs)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceWeaponAmmoDamagePower",
            static_cast<double>(stats.sourceWeaponAmmoDamagePower)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceWeaponDisabled",
            stats.sourceWeaponDisabled ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetCount",
            static_cast<double>(stats.targetCount)),
        bahamut::lua::LuaCallbackTableField::Table("aoeTargetHp", makeNumberListEntries(stats.aoeTargetHp)),
        bahamut::lua::LuaCallbackTableField::Table("aoeTargetMaxHp", makeNumberListEntries(stats.aoeTargetMaxHp)),
        bahamut::lua::LuaCallbackTableField::Table("targetElementalAffinity", makeNumberListEntries(stats.targetElementalAffinity)),
        bahamut::lua::LuaCallbackTableField::Table("targetAilmentResistance", makeNumberListEntries(stats.targetAilmentResistance)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceWeaponFrequency",
            static_cast<double>(stats.sourceWeaponFrequency)),
        bahamut::lua::LuaCallbackTableField::Number(
            "aoeTargetIndex",
            static_cast<double>(stats.aoeTargetIndex)),
        bahamut::lua::LuaCallbackTableField::Number(
            "aoeTargetDistance",
            stats.aoeTargetDistance),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceCombatDamageMultiplier",
            stats.sourceCombatDamageMultiplier),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetAegisBoon", stats.targetAegisBoon ? 1.0 : 0.0),
        lua::LuaCallbackTableField::Number(
            "targetForesight", stats.targetForesight ? 1.0 : 0.0),
        lua::LuaCallbackTableField::Number(
            "targetFeatherfoot", stats.targetFeatherfoot ? 1.0 : 0.0),
        lua::LuaCallbackTableField::Number(
            "targetRawEvadeRate", static_cast<double>(stats.targetRawEvadeRate)),
        lua::LuaCallbackTableField::Number(
            "targetCanBlock",
            stats.targetCanBlock ? 1.0 : 0.0),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetBlockRate",
            static_cast<double>(stats.targetBlockRate)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetBlock",
            static_cast<double>(stats.targetBlockReduction)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetParry",
            static_cast<double>(stats.targetParry)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetRawParryRate",
            static_cast<double>(stats.targetRawParryRate)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetRawBlockRate",
            static_cast<double>(stats.targetRawBlockRate)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceMagicAccuracy",
            static_cast<double>(stats.sourceMagicAccuracy)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetMagicEvasion",
            static_cast<double>(stats.targetMagicEvasion)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceAttackMagicPotency",
            static_cast<double>(stats.sourceAttackMagicPotency)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceHealingMagicPotency",
            static_cast<double>(stats.sourceHealingMagicPotency)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceElementalSkill",
            static_cast<double>(stats.sourceElementalSkill)),
        bahamut::lua::LuaCallbackTableField::Number(
            "targetMagicResistance",
            static_cast<double>(stats.targetMagicResistance)),
        bahamut::lua::LuaCallbackTableField::Number(
            "hitDirection",
            static_cast<double>(stats.hitDirection)),
        bahamut::lua::LuaCallbackTableField::Number(
            "isCombo",
            static_cast<double>(stats.isCombo ? 1 : 0)),
        bahamut::lua::LuaCallbackTableField::Number(
            "wasCrit",
            static_cast<double>(stats.wasCrit ? 1 : 0)),
        bahamut::lua::LuaCallbackTableField::Number(
            "comboStep",
            static_cast<double>(stats.skillComboStep)),
        bahamut::lua::LuaCallbackTableField::Number(
            "comboId1",
            static_cast<double>(stats.skillComboId1)),
        bahamut::lua::LuaCallbackTableField::Number(
            "comboId2",
            static_cast<double>(stats.skillComboId2)),
    };

    return bahamut::lua::LuaCallbackArgument::Table(
        std::move(fields),
        std::vector<bahamut::lua::LuaCallbackTableFunction>{});
}

std::string BuildBattleCommandScriptPath(const BattleCommandType type)
{
    for (const auto& [commandType, path] : kBattleCommandScripts)
    {
        if (commandType == type)
        {
            return std::string(path);
        }
    }
    return {};
}

std::string BuildBattleCommandScriptPath(const BattleCommandRequest& request)
{
    if (!request.scriptName.empty())
    {
        return request.scriptName;
    }
    return BuildBattleCommandScriptPath(request.commandType);
}

} // namespace bahamut::map
