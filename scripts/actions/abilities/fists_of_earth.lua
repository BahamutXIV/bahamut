-----------------------------------
-- Ability: Fists Of Earth
-- Command ID: 27105
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.enhanceStatusTier(caster, params, bahamut.trait.ENHANCED_FISTS_OF_EARTH)
    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.pugilist.useFistsStance(
        caster,
        target,
        params,
        action,
        actionContainer,
        bahamut.statusEffect.FISTS_OF_EARTH,
        { bahamut.statusEffect.FISTS_OF_FIRE, bahamut.statusEffect.FISTS_OF_WIND })
end

return abilityObject
