-----------------------------------
-- Weaponskill: Heavy Thrust
-- Command ID: 27273
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onCombo(caster, target, params)
    params.statusDuration = 10
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    -- A mob caster keeps the roll: a player's current attack target is unknown.
    if caster.isPlayer ~= false and not params.targetIsAttackingSource then
        params.statusChance = 0
    end

    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return weaponskillObject
