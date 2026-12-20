-----------------------------------
-- Weaponskill: Heavy Shot
-- Command ID: 27228
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

-- The shot needs the equipped bow and its arrows.
weaponskillObject.manualShot = true

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
