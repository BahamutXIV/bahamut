-----------------------------------
-- Ability: Shoulder Tackle
-- Command ID: 27108
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.monk.useShoulderTackle(caster, target, params, action, actionContainer)
end

return abilityObject
