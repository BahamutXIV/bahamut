-----------------------------------
-- Spell: Fire
-- Command ID: 27310
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 0.5 } -- client stat pair A
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)
end

return spellObject
