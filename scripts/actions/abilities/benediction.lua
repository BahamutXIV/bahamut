-----------------------------------
-- Ability: Benediction
-- Command ID: 27345
-- Uses missing HP for the feedback row; the runtime applies the heal.
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- Benediction heals allies although its catalog main target is the caster.
abilityObject.targetPolicy = 'friendly'

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.whiteMage.useBenediction(caster, target, params, action, actionContainer)
end

return abilityObject
