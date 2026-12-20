-----------------------------------
-- Ability: Tempered Will
-- Command ID: 27143
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    caster.statusEffects.removeStatusEffect(bahamut.statusEffect.FIXATION, actionContainer, bahamut.gameMessage.EFFECT_CONSUMED)
    caster.statusEffects.removeStatusEffect(bahamut.statusEffect.BIND2, actionContainer, bahamut.gameMessage.EFFECT_CONSUMED)
    caster.statusEffects.removeStatusEffect(bahamut.statusEffect.HEAVY, actionContainer, bahamut.gameMessage.EFFECT_CONSUMED)

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

return abilityObject
