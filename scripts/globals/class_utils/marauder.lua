-----------------------------------
-- Marauder Class Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.classUtils = bahamut.classUtils or {}
bahamut.classUtils.marauder = bahamut.classUtils.marauder or {}

function bahamut.classUtils.marauder.consumeExclusiveStance(caster, currentStatusId, opposingStatusId, actionContainer)
    caster.statusEffects.removeStatusEffect(opposingStatusId)

    local effect = caster.statusEffects.getStatusEffect(currentStatusId)
    if effect ~= nil then
        caster.statusEffects.removeStatusEffect(
            effect, actionContainer, bahamut.gameMessage.EFFECT_CONSUMED)
        return true
    end

    return false
end

function bahamut.classUtils.marauder.resetBerserkStacks(caster)
    local berserk = caster.statusEffects.getStatusEffect(bahamut.statusEffect.BERSERK2)
    if berserk == nil then
        return false
    end

    berserk.setExtra(0)
    return true
end

function bahamut.classUtils.marauder.applyProvokeTrait(caster, params)
    if caster.hasTrait(bahamut.trait.ENHANCED_PROVOKE) then
        params.statusChance = 1.0
        params.statusMagnitude = 20
    end
end

function bahamut.classUtils.marauder.useProvoke(caster, target, params, action, actionContainer)
    action.enmity = 550

    action.doAction(caster, target, params, actionContainer)
end

return bahamut.classUtils.marauder
