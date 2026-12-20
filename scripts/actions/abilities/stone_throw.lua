-----------------------------------
-- Ability: Stone Throw
-- Command ID: 22114
-- The row potency (the client magnitude, 50) is the raw physical
-- amount, as for Light Shot.
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return abilityObject
