-----------------------------------
-- Spell: Stonera
-- Command ID: 27356
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- A combo replaces the target-centered circle with the primary target alone.
spellObject.aoeOverride =
{
    onCombo = true,
    shape = bahamut.aoeType.NONE,
    origin = bahamut.aoeOrigin.TARGET,
}

function spellObject.onCombo(caster, target, params)
    bahamut.classUtils.conjurer.applyAreaCombo(params)
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statWeights = { intelligence = 0.5, mind = 0.5 } -- client stat pair A
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)

    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
