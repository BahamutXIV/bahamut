-----------------------------------
-- Weaponskill: Pounce
-- Command ID: 27114
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onPositional(caster, target, params)
    bahamut.classUtils.pugilist.applyPositionalStatusChance(params, 0.50)
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
