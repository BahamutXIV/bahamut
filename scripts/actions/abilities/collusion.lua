-----------------------------------
-- Ability: Collusion
-- Command ID: 27188
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.warrior.applyCollusionGearBonus(caster, params)

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return abilityObject
