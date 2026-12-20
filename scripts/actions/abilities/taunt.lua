-----------------------------------
-- Ability: Taunt
-- Command ID: 27102
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.reduceRecast(caster, params, bahamut.trait.SWIFT_TAUNT, 15000)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return abilityObject
