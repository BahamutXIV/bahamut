-----------------------------------
-- Ability: Power Surge
-- Command ID: 27261
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.enhanceStatusTier(caster, params, bahamut.trait.ENHANCED_POWER_SURGE)
    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.lancer.usePowerSurge(caster, target, params, action, actionContainer)
end

return abilityObject
