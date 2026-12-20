-----------------------------------
-- Job Utilities: Bard
-----------------------------------

bahamut = bahamut or {}
bahamut.jobUtils = bahamut.jobUtils or {}

bahamut.jobUtils.bard = bahamut.jobUtils.bard or {}

function bahamut.jobUtils.bard.configureBallad(caster, params)
    local mpPerTick = (0.8 * caster.getLevel()) - 20

    if caster.hasItemEquippedInSlot(bahamut.item.CHORAL_SHIRT, 10) then
        mpPerTick = mpPerTick + 6
    end

    if caster.statusEffects.hasStatusEffect(bahamut.statusEffect.BATTLE_VOICE) then
        mpPerTick = mpPerTick * 2
        params.statusTier = 2
    end

    params.statusMagnitude = mpPerTick
end

function bahamut.jobUtils.bard.configureMinuet(caster, params)
    local accuracy = caster.getLevel() - 15

    if caster.hasItemEquippedInSlot(bahamut.item.CHORAL_RINGBANDS, 13) then
        accuracy = accuracy + 25
    end

    if caster.statusEffects.hasStatusEffect(bahamut.statusEffect.BATTLE_VOICE) then
        accuracy = accuracy * 2
        params.statusTier = 2
    end

    params.statusMagnitude = accuracy
end

function bahamut.jobUtils.bard.configurePaeon(caster, params)
    local tpPerTick = 50

    if caster.hasItemEquippedInSlot(bahamut.item.CHORAL_TIGHTS, 12) then
        tpPerTick = 60
    end

    if caster.statusEffects.hasStatusEffect(bahamut.statusEffect.BATTLE_VOICE) then
        tpPerTick = tpPerTick * 2
        params.statusTier = 2
    end

    params.statusMagnitude = tpPerTick
end

function bahamut.jobUtils.bard.useBattleVoice(caster, target, actionContainer)
    if caster.actorId == target.actorId then
        caster.statusEffects.addStatusEffect(bahamut.statusEffect.BATTLE_VOICE, 1, 0, 30, 0)
    end

    target.statusEffects.addStatusEffect(bahamut.statusEffect.HP_BOOST, 1, 0, 60, 0)
end

function bahamut.jobUtils.bard.applyRainOfDeathCombo(params)
    params.statusChance = 0.75
end

return bahamut.jobUtils.bard
