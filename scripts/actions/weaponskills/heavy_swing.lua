-----------------------------------
-- Weaponskill: Heavy Swing
-- Command ID: 27190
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
