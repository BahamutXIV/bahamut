-----------------------------------
-- Ability: Benediction
-- Command ID: 27345
-- Uses missing HP for the feedback row; the runtime applies the heal.
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- Always centred on the caster. The row's party targets spread the heal.
abilityObject.targetPolicy = 'self'

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.whiteMage.useBenediction(caster, target, params, action, actionContainer)
end

return abilityObject
