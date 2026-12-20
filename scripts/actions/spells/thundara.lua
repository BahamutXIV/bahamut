-----------------------------------
-- Spell: Thundara
-- Command ID: 27314
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onCombo(caster, target, params)
    bahamut.classUtils.thaumaturge.applyThunderCombo(params)
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 1.0 } -- client stat pair A
    -- Fitted to uncomboed Thundara on Ifrit.
    action.amount = params.basePotency * 1.6

    action.doAction(caster, target, params, actionContainer)

    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
