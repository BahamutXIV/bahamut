-----------------------------------
-- Weaponskill: Disembowel
-- Command ID: 27272
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onCombo(caster, target, params)
    bahamut.jobUtils.dragoon.extendDisembowelComboEffect(params)
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
