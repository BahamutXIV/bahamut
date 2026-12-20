-----------------------------------
-- Spell: Frost II
-- Command ID: 28967
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Only a hostile mob takes this leaf, at its foe. A player keeps the generic path.
spellObject.hostileMobOnly = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    -- 10 damage per 3 s tick for 30 s. The shared row carries no status.
    params.statusId = bahamut.statusEffect.FROST
    params.statusDuration = 30
    params.statusChance = 0.9
    params.statusMagnitude = 10
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return spellObject
