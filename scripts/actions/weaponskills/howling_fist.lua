-----------------------------------
-- Weaponskill: Howling Fist
-- Command ID: 27116
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onPositional(caster, target, params)
    params.accuracyModifier = 50
end

function weaponskillObject.onCombo(caster, target, params)
    bahamut.classUtils.pugilist.applyComboPotencyBonus(params)
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
