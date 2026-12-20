-----------------------------------
-- Spell: Freeze
-- Command ID: 27319
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- castFreeze cuts the target's enmity toward the caster by 720.
spellObject.enmityCutMax = 720

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 1.0 } -- x1.0, below the client pair x1.5
    bahamut.jobUtils.blackMage.castFreeze(caster, target, params, action, actionContainer)
end

return spellObject
