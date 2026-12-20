-----------------------------------
-- Weaponskill: Brutal Swing
-- Command ID: 27193
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onPositional(caster, target, params)
    params.basePotency = params.basePotency * 1.2
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
