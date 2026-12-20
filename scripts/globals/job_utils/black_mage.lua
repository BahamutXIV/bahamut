-----------------------------------
-- Black Mage Job Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.jobUtils = bahamut.jobUtils or {}
bahamut.jobUtils.blackMage = bahamut.jobUtils.blackMage or {}

function bahamut.jobUtils.blackMage.useConvert(caster, target, params, action, actionContainer)
    local newMP = math.min(caster.getHP(), caster.mpMax)
    local newHP = math.min(caster.getMP(), caster.getMaxHP())
    caster.setHP(newHP)
    caster.setMP(newMP)

    action.doAction(caster, target, params, actionContainer)
end

function bahamut.jobUtils.blackMage.castFreeze(caster, target, params, action, actionContainer)
    params.enmityModifier = 0
    target.enmityContainer.updateEnmity(caster, -720)
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)
end

function bahamut.jobUtils.blackMage.castFlare(caster, target, params, action, actionContainer)
    action.amount = params.basePotency
    params.statusMagnitude = 20

    action.doAction(caster, target, params, actionContainer)

    action.tryStatus(caster, target, params, actionContainer, true)
end

return bahamut.jobUtils.blackMage
