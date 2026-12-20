-----------------------------------
-- Ability: Light Shot
-- Command ID: 27259
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- The recast is the equipped weapon's delay, not catalog seconds.
abilityObject.recastFollowsWeaponDelay = true
-- The shot needs the equipped bow and its arrows.
abilityObject.manualShot = true

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    action.hitNum = 1

    -- The shot swings like an auto-attack.
    action.formula = { kind = 'auto', potency = 1.0 }
    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
end

return abilityObject
