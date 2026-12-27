-----------------------------------
-- Spell: Shock Spikes
-- Command ID: 29027
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- A defence, so it goes on the caster despite the row's enemy target bits.
spellObject.targetPolicy = 'self'

-- A list caster only casts a routed spell. This one puts its row's status on
-- the caster and deals no damage.
function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.actions.noDamageStatus(caster, target, params, action, actionContainer)
end

return spellObject
