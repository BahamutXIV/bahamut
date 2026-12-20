-----------------------------------
-- Ability: Quelling Strike
-- Command ID: 27221
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.archer.useQuellingStrike(caster, target, params, action, actionContainer)
end

return abilityObject
