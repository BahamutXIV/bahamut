-----------------------------------
-- Ability: Chameleon
-- Command ID: 27223
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- Flat enmity cut on every mob tracking the user, not shared across mobs.
-- xivl-captures:studies/bluegartr-stat-tests/derived/enmity.csv:25
abilityObject.selfEnmityCut = 840

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.traits.reduceRecast(caster, params, bahamut.trait.SWIFT_CHAMELEON, 60000)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    action.doAction(caster, target, params, actionContainer)
end

return abilityObject
