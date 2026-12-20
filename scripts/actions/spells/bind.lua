-----------------------------------
-- Spell: Bind
-- Command ID: 28634
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Only a hostile mob takes this leaf. A player keeps the generic path.
spellObject.hostileMobOnly = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.actions.noDamageStatus(caster, target, params, action, actionContainer)
end

return spellObject
