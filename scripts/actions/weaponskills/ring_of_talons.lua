-----------------------------------
-- Weaponskill: Ring Of Talons
-- Command ID: 27277
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onCombo(caster, target, params)
    bahamut.jobUtils.dragoon.applyRingOfTalonsCombo(params)
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
