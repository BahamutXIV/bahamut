-----------------------------------
-- Weaponskill: Spirits Within
-- Command ID: 27159
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onCombo(caster, target, params)
    bahamut.jobUtils.paladin.applySpiritsWithinCombo(params)
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.jobUtils.paladin.scaleSpiritsWithin(caster, params)

    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)
end

return weaponskillObject
