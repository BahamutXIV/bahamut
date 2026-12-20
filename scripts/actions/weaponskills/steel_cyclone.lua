-----------------------------------
-- Weaponskill: Steel Cyclone
-- Command ID: 27192
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onWeaponSkillStart(caster, target, params)
    bahamut.jobUtils.warrior.applySteelCycloneRampage(caster, params)
    return 0
end

function weaponskillObject.onCombo(caster, target, params)
    bahamut.jobUtils.warrior.applySteelCycloneCombo(params)
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.jobUtils.warrior.applySteelCycloneStun(caster, target, params)

    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)

    action.tryStatus(caster, target, params, actionContainer, true)

    params.statusId = 0
end

return weaponskillObject
