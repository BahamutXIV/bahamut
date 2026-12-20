-----------------------------------
-- Ability: Dragonfire Dive
-- Command ID: 27268
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    params.statWeights = { piety = 1.5 } -- client stat pair A
    -- PIE alone: a lancer builds no attack magic.
    params.statsOnly = true
    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
end

return abilityObject
