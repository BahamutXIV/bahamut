#include "battle_command_registry.h"

#include "data/enums/action.h"

#include "ability.h"
#include "mobskill.h"
#include "spell.h"
#include "weapon_skill.h"

#include <array>
#include <string_view>
#include <utility>

namespace bahamut::map
{

namespace
{

static const BattleCommandSpec* FindDeclaredSpec(std::uint32_t commandId, ActionOwner owner)
{
    switch (owner)
    {
        case ActionOwner::Ability:
            if (const auto* found = FindAbility(commandId))
            {
                return &found->battle;
            }
            break;
        case ActionOwner::Spell:
            if (const auto* found = FindSpell(commandId))
            {
                return &found->battle;
            }
            break;
        case ActionOwner::WeaponSkill:
            if (const auto* found = FindWeaponSkill(commandId))
            {
                return &found->battle;
            }
            break;
        case ActionOwner::MobSkill:
            if (const auto* found = FindMobSkill(commandId))
            {
                return &found->battle;
            }
            break;
        default:
            break;
    }
    return nullptr;
}

} // namespace

bool BattleCommandRegistry::Register(std::uint32_t commandId, BattleCommandSpec spec)
{
    const auto owner = FindActionOwner(commandId);
    if (owner != ActionOwner::Unknown && !IsBattleActionOwner(owner))
    {
        return false;
    }
    // Declared metadata belongs to the action id, so a spec registered without it still gets it.
    if (const BattleCommandSpec* declared = FindDeclaredSpec(commandId, owner))
    {
        if (!spec.targetPolicy.has_value())
        {
            spec.targetPolicy = declared->targetPolicy;
        }
        if (spec.aoeRelation == AoeRelation::Hostile)
        {
            spec.aoeRelation = declared->aoeRelation;
        }
        spec.areaConversion           = spec.areaConversion || declared->areaConversion;
        spec.recastFollowsWeaponDelay = spec.recastFollowsWeaponDelay || declared->recastFollowsWeaponDelay;
        spec.ownClassScaledMp         = spec.ownClassScaledMp || declared->ownClassScaledMp;
        if (spec.enmityCutMax == 0U)
        {
            spec.enmityCutMax = declared->enmityCutMax;
        }
        spec.partyEnmity     = spec.partyEnmity || declared->partyEnmity;
        spec.comboHalvesCast = spec.comboHalvesCast || declared->comboHalvesCast;
        spec.manualShot      = spec.manualShot || declared->manualShot;
        spec.throwingWeapon  = spec.throwingWeapon || declared->throwingWeapon;
        if (spec.selfEnmityCut == 0U)
        {
            spec.selfEnmityCut = declared->selfEnmityCut;
        }
        if (spec.activationEnmity == 0U)
        {
            spec.activationEnmity = declared->activationEnmity;
        }
    }
    entries_.insert_or_assign(commandId, std::move(spec));
    return true;
}

BattleCommandRegistry MakeDeclaredBattleCommandRegistry()
{
    BattleCommandRegistry registry;
    const auto            addRoutes = [&registry](const auto& definitions)
    {
        for (const auto& definition : definitions)
        {
            if (definition.battle.scriptName.empty())
            {
                continue;
            }
            auto spec        = registry.Lookup(definition.id).value_or(BattleCommandSpec{});
            spec.commandType = definition.battle.commandType;
            ApplyGeneratedSpec(spec, definition.battle);
            registry.Register(definition.id, std::move(spec));
        }
    };
    addRoutes(GetAbilities());
    addRoutes(GetSpells());
    addRoutes(GetWeaponSkills());
    addRoutes(GetMobSkills());
    return registry;
}

} // namespace bahamut::map
