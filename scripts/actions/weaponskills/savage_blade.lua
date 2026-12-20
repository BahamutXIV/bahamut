-----------------------------------
-- Weaponskill: Savage Blade
-- Command ID: 27152
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

-- The combo hit equals the 113 that fit the retail Lv27 hits of 64 and 66.
function weaponskillObject.onCombo(caster, target, params)
    params.basePotency = params.basePotency * 1.076
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
