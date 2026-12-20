-----------------------------------
-- Ability: Excruciate
-- Command ID: 27302
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.enhanceStatusTier(
        caster, params, bahamut.trait.ENHANCED_EXCRUCIATE)

    -- The critical bonus ramps once per three seconds.
    params.statusTick = 3
    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
