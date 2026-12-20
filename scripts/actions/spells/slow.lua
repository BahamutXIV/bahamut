-----------------------------------
-- Spell: Slow
-- Command ID: 28630
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Only a hostile mob takes this leaf, at its foe. A player keeps the generic path.
spellObject.hostileMobOnly = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statusMagnitude = 15 -- percent added to attack delay
    bahamut.actions.noDamageStatus(caster, target, params, action, actionContainer)
end

return spellObject
