-----------------------------------
-- Ability: Sentinel
-- Command ID: 27140
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.enhanceStatusTier(
        caster, params, bahamut.trait.ENHANCED_SENTINEL)
    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
