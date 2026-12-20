-----------------------------------
-- Ability: Convert
-- Command ID: 27305
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.blackMage.useConvert(caster, target, params, action, actionContainer)
end

return abilityObject
