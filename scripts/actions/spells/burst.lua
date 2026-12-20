-----------------------------------
-- Spell: Burst
-- Command ID: 27316
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onCombo(caster, target, params)
    params.basePotency = params.basePotency * (2 - caster.getHPP() / 100)
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 1.5 } -- client stat pair A
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)

    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
