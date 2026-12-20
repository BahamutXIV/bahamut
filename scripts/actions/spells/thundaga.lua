-----------------------------------
-- Spell: Thundaga
-- Command ID: 27315
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onCombo(caster, target, params)
    bahamut.classUtils.thaumaturge.applyThunderCombo(params)
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 1.5 } -- client stat pair A
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)

    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
