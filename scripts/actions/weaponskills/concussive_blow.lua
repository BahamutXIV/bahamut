-----------------------------------
-- Weaponskill: Concussive Blow
-- Command ID: 27111
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onPositional(caster, target, params)
    bahamut.classUtils.pugilist.applyPositionalStatusChance(params, 0.75)
end

function weaponskillObject.onCombo(caster, target, params)
    bahamut.classUtils.pugilist.applyComboPotencyBonus(params)
end


function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
