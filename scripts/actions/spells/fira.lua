-----------------------------------
-- Spell: Fira
-- Command ID: 27311
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- A combo follow-up casts in half the time.
spellObject.comboHalvesCast = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 1.0 } -- client stat pair A
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)
end

return spellObject
