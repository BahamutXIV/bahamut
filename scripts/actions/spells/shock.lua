-----------------------------------
-- Spell: Shock
-- Command ID: 28978
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Only a hostile mob takes this leaf, at its foe. A player keeps the generic path.
spellObject.hostileMobOnly = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    -- 4 damage per tick, read from video (inferred). CALIBRATION: duration and chance.
    params.statusId = bahamut.statusEffect.SHOCK
    params.statusDuration = 30
    params.statusChance = 0.9
    params.statusMagnitude = 4
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return spellObject
