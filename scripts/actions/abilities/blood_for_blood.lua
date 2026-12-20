-----------------------------------
-- Ability: Blood For Blood
-- Command ID: 27264
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.enhanceStatusTier(caster, params, bahamut.trait.ENHANCED_BLOOD_FOR_BLOOD)

    bahamut.classUtils.traits.reduceRecast(caster, params, bahamut.trait.SWIFT_BLOOD_FOR_BLOOD, 15000)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
