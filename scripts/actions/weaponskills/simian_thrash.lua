-----------------------------------
-- Weaponskill: Simian Thrash
-- Command ID: 27112
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onCombo(caster, target, params)
    bahamut.classUtils.pugilist.applyComboPotencyBonus(params)
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
