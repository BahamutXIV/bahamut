-----------------------------------
-- Ability: Refill
-- Command ID: 27258
-- Refill does not restock arrows; it resolves with its animation only.
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.archer.useRefill(caster, target, params, action, actionContainer)
end

return abilityObject
