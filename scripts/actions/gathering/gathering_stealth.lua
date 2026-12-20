-----------------------------------
-- Ability: Gathering Stealth
-- Command IDs: 29873-29876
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
