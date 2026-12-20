-----------------------------------
-- Spell: Flare
-- Command ID: 27318
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 1.5 } -- client stat pair A
    bahamut.jobUtils.blackMage.castFlare(caster, target, params, action, actionContainer)
end

return spellObject
