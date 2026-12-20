-----------------------------------
-- Spell: Sleep
-- Command ID: 27306
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.actions.noDamageStatus(caster, target, params, action, actionContainer)
end

return spellObject
