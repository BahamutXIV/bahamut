-----------------------------------
-- Ability: Aegis Boon
-- Command ID: 27141
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.reduceRecast(caster, params, bahamut.trait.SWIFT_AEGIS_BOON, 15000)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
