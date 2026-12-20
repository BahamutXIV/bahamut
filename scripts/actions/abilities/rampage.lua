-----------------------------------
-- Ability: Rampage
-- Command ID: 27184
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.enhanceStatusTier(caster, params, bahamut.trait.ENHANCED_RAMPAGE)

    -- One stack fades per five seconds.
    params.statusTick = 5
    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    if not bahamut.classUtils.marauder.consumeExclusiveStance(
            caster,
            bahamut.statusEffect.RAMPAGE2,
            bahamut.statusEffect.BERSERK2,
            actionContainer) then
        action.doAction(caster, target, params, actionContainer)
        action.tryStatus(caster, caster, params, actionContainer, true)
    end
end

return abilityObject
