-----------------------------------
-- Spell: Holy
-- Command ID: 27359
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 1.0, mind = 1.0 } -- client stat pair A
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)

    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
