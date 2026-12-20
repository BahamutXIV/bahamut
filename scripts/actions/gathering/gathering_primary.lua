-----------------------------------
-- Ability: Gathering Primary Attribute
-- Command IDs: 29736-29738
-----------------------------------

---@type BahamutGatheringScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.gathering.useAbility(caster, target, params, action, actionContainer)
end

function abilityObject.onGatheringAction(source, target, command)
    return bahamut.actions.runGathering(abilityObject, source, target, command)
end

return abilityObject
