#include "action_owner.h"
#include "ability.h"
#include "command/parley_actions.h"
#include "crafting/synthesis_actions.h"
#include "gathering/gathering_actions.h"
#include "mob/mob_transitions.h"
#include "mobskill.h"
#include "spell.h"
#include "weapon_skill.h"

namespace bahamut::map
{

ActionOwner FindActionOwner(std::uint32_t id)
{
    if (FindAbility(id))
    {
        return ActionOwner::Ability;
    }
    if (FindSpell(id))
    {
        return ActionOwner::Spell;
    }
    if (FindWeaponSkill(id))
    {
        return ActionOwner::WeaponSkill;
    }
    if (FindMobSkill(id))
    {
        return ActionOwner::MobSkill;
    }
    if (FindGatheringAction(id))
    {
        return ActionOwner::GatheringAction;
    }
    if (FindSynthesisAction(id))
    {
        return ActionOwner::SynthesisAction;
    }
    if (FindParleyAction(id))
    {
        return ActionOwner::ParleyAction;
    }
    if (IsMobTransition(id))
    {
        return ActionOwner::MobTransition;
    }
    return ActionOwner::Unknown;
}

bool IsBattleActionOwner(ActionOwner owner) noexcept
{
    return owner == ActionOwner::Ability || owner == ActionOwner::Spell ||
           owner == ActionOwner::WeaponSkill || owner == ActionOwner::MobSkill;
}

bool IsPlayerBattleAction(std::uint32_t id)
{
    const auto owner = FindActionOwner(id);
    return owner == ActionOwner::Unknown || owner == ActionOwner::Ability ||
           owner == ActionOwner::Spell || owner == ActionOwner::WeaponSkill;
}

bool IsMobBattleAction(std::uint32_t id, bool hostile)
{
    if (FindMobSkill(id) || FindAbility(id) || FindWeaponSkill(id))
    {
        return true;
    }
    if (const auto* spell = FindSpell(id))
    {
        return spell->mobUsable || (!hostile && spell->alliedMobUsable);
    }
    return false;
}

} // namespace bahamut::map
