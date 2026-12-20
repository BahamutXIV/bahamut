#include "lua_mob_battle_command.h"
#include "data/enums/modifier.h"
#include "lua_binding_names.h"

#include <array>
#include <string_view>
#include <utility>

namespace bahamut::map
{
namespace
{

constexpr std::array<std::pair<BattleCommandType, std::string_view>, 2>
    kMobBattleCommandScripts = { {
        { BattleCommandType::AutoAttack, "actions/auto_attack" },
        { BattleCommandType::WeaponSkill, "actions/mobskills/default" },
    } };

} // namespace

bahamut::lua::LuaCallbackArgument MakeMobArgument(
    const MobState& mob, const MobBehaviorCatalog& behaviors, std::vector<std::int32_t> traitIds)
{
    const MobBehavior*                                            behavior = behaviors.BehaviorFor(mob);
    std::vector<bahamut::lua::LuaCallbackStatusEffectLookupEntry> statuses;
    if (behavior != nullptr && behavior->exposesStatuses)
    {
        for (const StatusEffect& effect : mob.statusEffects.Effects())
        {
            const std::uint32_t                              raw = ToRawEffectId(effect.id);
            bahamut::lua::LuaCallbackStatusEffectLookupEntry row;
            row.statusEffectId = raw >= 200000U ? raw : raw + 200000U;
            row.statusId       = static_cast<std::uint16_t>(row.statusEffectId - 200000U);
            row.duration       = effect.durationMs / 1000U;
            row.magnitude      = effect.magnitude;
            row.tick           = effect.tickIntervalMs / 1000U;
            row.tier           = effect.tier;
            row.extra          = effect.extra;
            statuses.push_back(row);
        }
    }
    std::vector<bahamut::lua::LuaCallbackTableField> fields = {
        bahamut::lua::LuaCallbackTableField::Number(
            "actorId",
            static_cast<double>(mob.actorId)),
        bahamut::lua::LuaCallbackTableField::Number(
            "classId",
            static_cast<double>(mob.classId)),
        bahamut::lua::LuaCallbackTableField::Boolean("isPlayer", false),
        bahamut::lua::LuaCallbackTableField::Number("battleNpcId", static_cast<double>(mob.battleNpcId)),
        bahamut::lua::LuaCallbackTableField::Number("level", static_cast<double>(mob.level)),
        bahamut::lua::LuaCallbackTableField::Number(
            "hp",
            static_cast<double>(mob.hp)),
        bahamut::lua::LuaCallbackTableField::Number(
            "hpMax",
            static_cast<double>(mob.hpMax)),
        bahamut::lua::LuaCallbackTableField::Number(
            "mp",
            static_cast<double>(mob.mp)),
        bahamut::lua::LuaCallbackTableField::Number(
            "mpMax",
            static_cast<double>(mob.mpMax)),
        bahamut::lua::LuaCallbackTableField::Number(
            "tp",
            static_cast<double>(mob.tp)),
        bahamut::lua::LuaCallbackTableField::Table(
            "statusEffects",
            {},
            { bahamut::lua::LuaCallbackTableFunction::StatusEffectLookupById(
                  "getStatusEffect", std::move(statuses)),
              bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
                  "addStatusEffect", static_cast<double>(mob.actorId)),
              bahamut::lua::LuaCallbackTableFunction::RecordCall(
                  "removeStatusEffect") }),
    };

    std::vector<bahamut::lua::LuaCallbackTableFunction> functions = {
        bahamut::lua::LuaCallbackTableFunction::RecordCall(
            std::string(kPushActionResultFunction)),
        bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
            "setHP", static_cast<double>(mob.actorId)),
        bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
            "setMP", static_cast<double>(mob.actorId)),
        bahamut::lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
            "setTP", static_cast<double>(mob.actorId)),
    };

    if (behavior != nullptr && behavior->tierStatus.has_value())
    {
        // Only a behavior with a tiered hit status publishes this landed-hit event.
        functions.push_back(bahamut::lua::LuaCallbackTableFunction::RecordCall("onNormalActionHit"));
    }
    if (mob.currentJob != 0U && mob.currentJob <= 255U && mob.level != 0U)
    {
        functions.push_back(bahamut::lua::LuaCallbackTableFunction::Number("getClass", mob.currentJob));
        functions.push_back(bahamut::lua::LuaCallbackTableFunction::Number("getLevel", mob.level));
    }
    else
    {
        traitIds.clear();
        functions.push_back(bahamut::lua::LuaCallbackTableFunction::Nil("getClass"));
        functions.push_back(bahamut::lua::LuaCallbackTableFunction::Nil("getLevel"));
    }
    functions.push_back(bahamut::lua::LuaCallbackTableFunction::BooleanForNumberArgumentSet(
        "hasTrait", std::move(traitIds)));
    // Native modifier ids through DAMAGE_TAKEN_UP (5057), the last pinned id.
    // Base attributes use the same actual MobParameters that combat consumes.
    std::vector<std::int32_t> modifiers(static_cast<std::size_t>(bahamut::kDamageTakenUpModifierId) + 1U, 0);
    modifiers[bahamut::kStrengthModifierId]     = mob.strength;
    modifiers[bahamut::kVitalityModifierId]     = mob.vitality;
    modifiers[bahamut::kDexterityModifierId]    = mob.dexterity;
    modifiers[bahamut::kIntelligenceModifierId] = mob.intelligence;
    modifiers[bahamut::kMindModifierId]         = mob.mind;
    modifiers[bahamut::kPietyModifierId]        = mob.piety;
    for (const auto& [id, value] : mob.mobModifiers)
    {
        if (id < modifiers.size())
        {
            modifiers[id] += value;
        }
    }
    functions.push_back(bahamut::lua::LuaCallbackTableFunction::NumberForNumberArgumentMap(
        "getMod", std::move(modifiers)));
    return bahamut::lua::LuaCallbackArgument::Table(
        std::move(fields), std::move(functions));
}

std::string BuildMobBattleCommandScriptPath(const BattleCommandType type)
{
    for (const auto& [commandType, path] : kMobBattleCommandScripts)
    {
        if (commandType == type)
        {
            return std::string(path);
        }
    }
    return {};
}

std::string BuildMobBattleCommandScriptPath(const BattleCommandRequest& request)
{
    if (!request.scriptName.empty())
    {
        return request.scriptName;
    }
    return BuildMobBattleCommandScriptPath(request.commandType);
}

} // namespace bahamut::map
