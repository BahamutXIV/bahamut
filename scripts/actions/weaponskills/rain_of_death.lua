-----------------------------------
-- Weaponskill: Rain Of Death
-- Command ID: 27232
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onCombo(caster, target, params)
    bahamut.jobUtils.bard.applyRainOfDeathCombo(params)
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
