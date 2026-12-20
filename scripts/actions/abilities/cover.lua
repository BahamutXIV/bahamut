-----------------------------------
-- Ability: Cover
-- Command ID: 27146
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.paladin.applyCover(caster)

    action.doAction(caster, target, params, actionContainer)
    -- Covered goes on a party member; Cover on self leaves only the caster's Cover.
    if target ~= nil and target.actorId ~= caster.actorId then
        action.tryStatus(caster, target, params, actionContainer, true)
    end
end

return abilityObject
