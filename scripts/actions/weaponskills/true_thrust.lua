-----------------------------------
-- Weaponskill: True Thrust
-- Command ID: 27269
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onPositional(caster, target, params)
    params.accuracyModifier = 50
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
