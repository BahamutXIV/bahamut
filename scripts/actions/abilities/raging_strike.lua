-----------------------------------
-- Ability: Raging Strike
-- Command ID: 27225
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.archer.applyRagingStrike(caster, params)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.archer.useRagingStrike(caster, target, params, action, actionContainer)
end

return abilityObject
