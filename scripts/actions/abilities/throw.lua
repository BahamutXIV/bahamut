-----------------------------------
-- Ability: Throw
-- Command ID: 22113
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- The throw needs the equipped throwing weapon and does not use it up.
abilityObject.throwingWeapon = true

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    action.hitNum = 1

    -- CALIBRATION: the thrown weapon swings like an auto-attack.
    action.formula = { kind = 'auto', potency = 1.0 }
    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
end

return abilityObject
