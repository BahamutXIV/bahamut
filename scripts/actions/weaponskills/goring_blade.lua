-----------------------------------
-- Weaponskill: Goring Blade
-- Command ID: 27153
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onWeaponSkillStart(caster, target, params)
    params.statusMagnitude = 25
    return 0
end

function weaponskillObject.onPositional(caster, target, params)
    params.statusChance = 0.90
end

function weaponskillObject.onCombo(caster, target, params)
    params.statusMagnitude = 38
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
