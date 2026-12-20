-----------------------------------
-- Weaponskill: Aura Pulse
-- Command ID: 27113
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onCombo(caster, target, params)
    params.statusChance = 0.50
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
