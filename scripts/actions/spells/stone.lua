-----------------------------------
-- Spell: Stone
-- Command ID: 27355
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 0.25, mind = 0.25 } -- client stat pair A
    action.amount = params.basePotency * 1.1
    params.statusMagnitude = 50

    action.doAction(caster, target, params, actionContainer)

    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
