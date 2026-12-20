-----------------------------------
-- Spell: Aerora
-- Command ID: 27354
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

    local dispelled = target.statusEffects.getRandomEffectByFlag(bahamut.statusEffectFlags.LOSE_ON_DISPEL)
    if dispelled ~= nil then
        target.statusEffects.removeStatusEffect(dispelled, actionContainer, bahamut.gameMessage.EFFECT_DISPELLED)
    end
end

return spellObject
