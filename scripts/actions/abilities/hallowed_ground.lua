-----------------------------------
-- Ability: Hallowed Ground
-- Command ID: 27148
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- Flat enmity, split across engaged mobs.
abilityObject.activationEnmity = 1140

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
