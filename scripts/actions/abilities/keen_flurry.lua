-----------------------------------
-- Ability: Keen Flurry
-- Command ID: 27265
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.enhanceStatusTier(caster, params, bahamut.trait.ENHANCED_KEEN_FLURRY)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    -- CALIBRATION: the use costs 10 % of current HP.
    local cost = math.floor(caster.getHP() * 0.10)
    if cost > 0 then
        caster.delHP(cost, actionContainer)
    end

    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
