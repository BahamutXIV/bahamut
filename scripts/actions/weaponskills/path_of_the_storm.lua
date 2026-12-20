-----------------------------------
-- Weaponskill: Path Of The Storm
-- Command ID: 27196
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onPositional(caster, target, params)
    params.statusChance = 0.50
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
