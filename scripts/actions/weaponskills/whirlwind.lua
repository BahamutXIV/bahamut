-----------------------------------
-- Weaponskill: Whirlwind
-- Command ID: 27197
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onCombo(caster, target, params)
    if bahamut.classUtils.marauder.resetBerserkStacks(caster) then
        params.basePotency = params.basePotency * 1.5
    end
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
