-----------------------------------
-- Weaponskill: Dragon Kick
-- Command ID: 27118
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

-- The weaponskill lock is the combo bonus; the action row has no positional bonus.
function weaponskillObject.onCombo(caster, target, params)
    bahamut.classUtils.pugilist.applyPositionalStatusChance(params, 0.50)
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.jobUtils.monk.useDragonKick(caster, target, params, action, actionContainer)
end

return weaponskillObject
