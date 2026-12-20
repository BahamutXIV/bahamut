-----------------------------------
-- Ability: Cleric Stance
-- Command ID: 27342
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    local buff = caster.statusEffects.getStatusEffect(bahamut.statusEffect.CLERIC_STANCE)

    if buff ~= nil then
        caster.statusEffects.removeStatusEffect(buff, actionContainer, bahamut.gameMessage.EFFECT_CONSUMED)
    else
        action.doAction(caster, target, params, actionContainer)
        action.tryStatus(caster, caster, params, actionContainer, true)
    end
end

return abilityObject
