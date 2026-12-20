-----------------------------------
-- Ability: Refill (arrow stock row, SQL name refill)
-- Command ID: 22310
-- The row does not restock arrows; it resolves with its animation only.
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.archer.useRefill(caster, target, params, action, actionContainer)
end

return abilityObject
