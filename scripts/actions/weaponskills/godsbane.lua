-----------------------------------
-- Weaponskill: Godsbane
-- Command ID: 27195
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onWeaponSkillStart(caster, target, params)
    if bahamut.classUtils.marauder.resetBerserkStacks(caster) then
        params.accuracyModifier = 50
    end

    return 0
end

function weaponskillObject.onCombo(caster, target, params)
    params.critRateBonus = 200
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
