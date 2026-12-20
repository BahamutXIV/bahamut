-----------------------------------
-- Ability: Spinning Heel
-- Command ID: 27107
-- Spinning Heel ends Hundred Fists. The two never run together.
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.monk.useSpinningHeel(caster, target, params, action, actionContainer)
end

return abilityObject
