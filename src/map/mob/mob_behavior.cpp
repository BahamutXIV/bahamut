#include "mob/mob_behavior.h"

#include "battle/combat_status.h"
#include "mob/mob_skill_list.h"
#include "mob/mob_spell_list.h"
#include "spell.h"

#include <algorithm>
#include <string>
#include <utility>

namespace bahamut::map
{

bool MobBehavior::Matches(const MobState& mob) const noexcept
{
    return mob.poolId == cohort.poolId && mob.classId == cohort.classId && mob.currentJob == cohort.job &&
           mob.skillListId == cohort.skillListId && mob.zoneId == cohort.zoneId &&
           mob.level >= cohort.minLevel && mob.level <= cohort.maxLevel &&
           (!cohort.spellListId.has_value() || mob.spellListId == *cohort.spellListId) &&
           (!cohort.caster.has_value() || mob.isCaster == *cohort.caster) &&
           !mob.isNotorious && mob.owningSessionId == 0U && mob.owningContentAreaId == 0U;
}

const MobBehaviorCommand* MobBehavior::FindCommand(const std::uint32_t commandId) const noexcept
{
    const auto found = std::find_if(commands.begin(), commands.end(), [commandId](const MobBehaviorCommand& command)
                                    {
                                        return command.id == commandId;
                                    });
    return found == commands.end() ? nullptr : &*found;
}

bool MobBehavior::HasSpell(const std::uint32_t spellId) const noexcept
{
    return std::find(spells.begin(), spells.end(), spellId) != spells.end();
}

MobBehaviorCatalog::MobBehaviorCatalog(std::vector<MobBehavior> behaviors, MobBehaviorCompanions companions)
: behaviors_(std::move(behaviors))
, companions_(std::move(companions))
{
    for (std::size_t index = 0U; index < behaviors_.size(); ++index)
    {
        byPool_.emplace(behaviors_[index].cohort.poolId, index);
        for (const MobBehaviorCommand& command : behaviors_[index].commands)
        {
            byCommand_.emplace(command.id, index);
        }
    }
}

const MobBehavior* MobBehaviorCatalog::BehaviorFor(const MobState& mob) const noexcept
{
    const auto found = byPool_.find(mob.poolId);
    if (found == byPool_.end())
    {
        return nullptr;
    }
    const MobBehavior& behavior = behaviors_[found->second];
    return behavior.Matches(mob) ? &behavior : nullptr;
}

const MobBehavior* MobBehaviorCatalog::OwnerOf(const std::uint32_t commandId) const noexcept
{
    const auto found = byCommand_.find(commandId);
    return found == byCommand_.end() ? nullptr : &behaviors_[found->second];
}

const MobBehaviorCommand* MobBehaviorCatalog::AdmittedCommand(const MobState& mob, const std::uint32_t commandId) const noexcept
{
    const MobBehavior* owner = OwnerOf(commandId);
    return owner != nullptr && owner->Matches(mob) ? owner->FindCommand(commandId) : nullptr;
}

bool MobBehaviorCatalog::CohortRefuses(const MobState& mob, const std::uint32_t commandId) const noexcept
{
    const MobBehavior* owner = OwnerOf(commandId);
    return owner != nullptr && !owner->Matches(mob);
}

bool MobBehaviorCatalog::ControlPrevents(
    const MobState&                        mob,
    const std::uint32_t                    commandId,
    const std::optional<BattleCommandType> type,
    const std::uint64_t                    nowMillis) const
{
    const MobBehavior* owner = OwnerOf(commandId);
    if (owner == nullptr)
    {
        return false;
    }
    switch (owner->prevention)
    {
        case MobBehaviorPrevention::Ability:
            return HasLiveStatusFlag(mob.statusEffects, static_cast<std::uint32_t>(ControlPrevent::Ability), nowMillis);
        case MobBehaviorPrevention::CommandType:
            return type.has_value() && TypePrevented(mob, *type, nowMillis);
        case MobBehaviorPrevention::None:
            break;
    }
    return false;
}

bool MobBehaviorCatalog::TypePrevented(const MobState& mob, const BattleCommandType type, const std::uint64_t nowMillis) const
{
    const MobBehavior* behavior = BehaviorFor(mob);
    if (behavior == nullptr || behavior->prevention != MobBehaviorPrevention::CommandType)
    {
        return false;
    }
    const auto flag = type == BattleCommandType::Ability ? static_cast<std::uint32_t>(ControlPrevent::Ability)
                                                         : static_cast<std::uint32_t>(ControlPrevent::WeaponSkill);
    return HasLiveStatusFlag(mob.statusEffects, flag, nowMillis);
}

const MobBehavior* MobBehaviorCatalog::CasterBehaviorFor(const MobState& mob) const noexcept
{
    const MobBehavior* behavior = BehaviorFor(mob);
    return behavior != nullptr && behavior->casting.has_value() ? behavior : nullptr;
}

bool MobBehaviorCatalog::CanUseSpell(const MobState& mob, const std::uint32_t spellId) const
{
    const MobBehavior* behavior = BehaviorFor(mob);
    if (behavior == nullptr || !behavior->HasSpell(spellId))
    {
        return false;
    }
    const Spell* spell = FindSpell(spellId);
    return spell != nullptr && spell->classId == mob.currentJob && spell->level <= mob.level;
}

const MobBehaviorCompanion* MobBehaviorCatalog::ResolveCompanion(const std::uint32_t mainHandGraphic) const noexcept
{
    const std::uint32_t family = mainHandGraphic >> 20U;
    const auto          found  = std::find_if(companions_.presets.begin(), companions_.presets.end(), [family](const MobBehaviorCompanion& preset)
                                              {
                                        return preset.weaponFamily == family;
                                              });
    return found == companions_.presets.end() ? nullptr : &*found;
}

const MobBehaviorCatalog& NoMobBehaviors() noexcept
{
    static const MobBehaviorCatalog none;
    return none;
}

std::shared_ptr<const MobBehaviorCatalog> EmptyMobBehaviorCatalog()
{
    static const std::shared_ptr<const MobBehaviorCatalog> none = std::make_shared<const MobBehaviorCatalog>();
    return none;
}

std::string ValidateMobBehaviorLists(
    const MobBehaviorCatalog&  catalog,
    const MobSkillListCatalog& skillLists,
    const MobSpellListCatalog& spellLists)
{
    for (const MobBehavior& behavior : catalog.Behaviors())
    {
        const std::vector<std::uint32_t>* skills = skillLists.Find(behavior.cohort.skillListId);
        if (skills == nullptr)
        {
            // An absent list leaves the behavior's commands unavailable, as a map
            // without that content always did.
            continue;
        }
        for (const MobBehaviorCommand& command : behavior.commands)
        {
            if (std::find(skills->begin(), skills->end(), command.id) == skills->end())
            {
                return "mob behavior " + behavior.name + ": command " + std::to_string(command.id) + " is not in skill list " +
                       std::to_string(behavior.cohort.skillListId);
            }
        }
        if (behavior.spells.empty())
        {
            continue;
        }
        const std::vector<std::uint32_t>* spells =
            behavior.cohort.spellListId.has_value() ? spellLists.Find(*behavior.cohort.spellListId) : nullptr;
        if (spells == nullptr)
        {
            continue;
        }
        for (const std::uint32_t spellId : behavior.spells)
        {
            if (std::find(spells->begin(), spells->end(), spellId) == spells->end())
            {
                return "mob behavior " + behavior.name + ": spell " + std::to_string(spellId) + " is not in spell list " +
                       std::to_string(*behavior.cohort.spellListId);
            }
        }
    }
    return {};
}

} // namespace bahamut::map
