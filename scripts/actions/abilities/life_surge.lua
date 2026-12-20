-----------------------------------
-- Ability: Life Surge
-- Command ID: 27262
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.enhanceStatusTier(caster, params, bahamut.trait.ENHANCED_LIFE_SURGE)
    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.lancer.useLifeSurge(caster, target, params, action, actionContainer)
end

return abilityObject
