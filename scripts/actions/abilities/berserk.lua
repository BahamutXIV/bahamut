-----------------------------------
-- Ability: Berserk
-- Command ID: 27183
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.enhanceStatusTier(caster, params, bahamut.trait.ENHANCED_BERSERK)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    if not bahamut.classUtils.marauder.consumeExclusiveStance(
            caster,
            bahamut.statusEffect.BERSERK2,
            bahamut.statusEffect.RAMPAGE2,
            actionContainer) then
        action.doAction(caster, target, params, actionContainer)
        action.tryStatus(caster, caster, params, actionContainer, true)
    end
end

return abilityObject
