-----------------------------------
-- Ability: Barrage
-- Command ID: 27224
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    params.statusMagnitude = 4

    if caster.hasTrait(bahamut.trait.ENHANCED_BARRAGE) then
        params.statusMagnitude = 5
    end

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

return abilityObject
