-----------------------------------
-- Weaponskill: Full Thrust
-- Command ID: 27279
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)

    caster.addTP(1000)
end

return weaponskillObject
