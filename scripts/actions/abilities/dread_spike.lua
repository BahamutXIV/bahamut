-----------------------------------
-- Ability: Dread Spike
-- Command ID: 27263
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.lancer.useDreadSpike(caster, target, params, action, actionContainer)
end

return abilityObject
