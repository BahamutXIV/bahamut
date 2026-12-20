-----------------------------------
-- Weaponskill: Chaos Thrust
-- Command ID: 27276
-- Crits deal 0.2 more than the level-adjusted crit multiplier.
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onWeaponSkillStart(caster, target, params)
    params.critDamageBonus = 0.2

    return 0
end

function weaponskillObject.onCombo(caster, target, params)
    params.bonusCritRate = 100
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
