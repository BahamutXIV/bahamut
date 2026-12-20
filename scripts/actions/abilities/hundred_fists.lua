-----------------------------------
-- Ability: Hundred Fists
-- Command ID: 27106
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.monk.useHundredFists(caster, target, params, action, actionContainer)
end

return abilityObject
