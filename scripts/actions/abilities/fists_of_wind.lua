-----------------------------------
-- Ability: Fists Of Wind
-- Command ID: 27109
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.monk.useFistsOfWind(caster, target, params, action, actionContainer)
end

return abilityObject
