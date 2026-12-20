-----------------------------------
-- Spell: Scourge II
-- Command ID: 28593
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Only a hostile mob takes this leaf, at its foe. A player keeps the generic path.
spellObject.hostileMobOnly = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statusId = bahamut.statusEffect.SCOURGE
    params.statusMagnitude = 10 -- the magic resistance Scourge removes
    bahamut.actions.noDamageStatus(caster, target, params, action, actionContainer)
end

return spellObject
