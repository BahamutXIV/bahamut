-----------------------------------
-- Paladin Job Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.jobUtils = bahamut.jobUtils or {}
bahamut.jobUtils.paladin = bahamut.jobUtils.paladin or {}

function bahamut.jobUtils.paladin.applyCover(caster)
    local coverTier = 1
    if caster.hasItemEquippedInSlot(bahamut.item.GALLANT_SURCOAT, 10) then
        coverTier = 2
    end

    caster.statusEffects.addStatusEffect(bahamut.statusEffect.COVER, coverTier, 0, 15, 0)
end

function bahamut.jobUtils.paladin.applyDivineVeilGearBonus(caster, params)
    if caster.hasItemEquippedInSlot(bahamut.item.GALLANT_CUISSES, 12) then
        params.statusTier = 2
    end
end

function bahamut.jobUtils.paladin.useDivineVeil(caster, target, params, action, actionContainer)
    bahamut.jobUtils.paladin.applyDivineVeilGearBonus(caster, params)
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

function bahamut.jobUtils.paladin.applyHolySuccorGearBonus(caster, action)
    if caster.hasItemEquippedInSlot(bahamut.item.GALLANT_GAUNTLETS, 13) then
        action.amount = action.amount * 1.10
    end
end

function bahamut.jobUtils.paladin.applyHolySuccorAbsorb(caster, target, action, actionContainer)
    if caster ~= target then
        actionContainer.addHPAbsorbAction(caster.actorId, bahamut.gameMessage.HP_RECOVERED, action.amount / 2)
    end
end

function bahamut.jobUtils.paladin.applySpiritsWithinCombo(params)
    params.enmityModifier = 2.5
end

function bahamut.jobUtils.paladin.scaleSpiritsWithin(caster, params)
    params.basePotency = params.basePotency * (caster:getHPP() + 25) / 125
end

return bahamut.jobUtils.paladin
