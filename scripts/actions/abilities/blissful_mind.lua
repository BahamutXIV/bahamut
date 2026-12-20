-----------------------------------
-- Ability: Blissful Mind
-- Command ID: 27343
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.jobUtils.whiteMage.applyBlissfulMind(caster, params)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.whiteMage.useBlissfulMind(caster, target, params, action, actionContainer)
end

return abilityObject
