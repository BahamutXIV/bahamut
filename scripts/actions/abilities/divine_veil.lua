-----------------------------------
-- Ability: Divine Veil
-- Command ID: 27147
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.paladin.useDivineVeil(caster, target, params, action, actionContainer)
end

return abilityObject
