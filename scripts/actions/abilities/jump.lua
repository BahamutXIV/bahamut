-----------------------------------
-- Ability: Jump
-- Command ID: 27266
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    -- An auto-attack swing plus 1.2 times the expected weapon damage.
    action.formula = { kind = 'auto', potency = 1.0, flatExpectedWeapons = 1.2 }
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)
end

return abilityObject
