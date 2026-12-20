-----------------------------------
-- Weaponskill: War Drum
-- Command ID: 27157
-- 380 flat enmity.
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = params.basePotency

    action.enmity = action.enmity + 380
    action.doAction(caster, target, params, actionContainer)
end

return weaponskillObject
