-----------------------------------
-- Ability: Vengeance
-- Command ID: 27186
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.jobUtils.warrior.applyVengeanceGearBonus(caster, params)
    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
