-----------------------------------
-- Weaponskill: Impulse Drive
-- Command ID: 27275
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onPositional(caster, target, params)
    params.basePotency = params.basePotency * 1.25
end

function weaponskillObject.onCombo(caster, target, params)
    params.bonusCritRate = 200
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
