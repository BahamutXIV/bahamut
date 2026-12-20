-----------------------------------
-- Job Utilities: Monk
-----------------------------------

bahamut = bahamut or {}
bahamut.jobUtils = bahamut.jobUtils or {}

bahamut.jobUtils.monk = bahamut.jobUtils.monk or {}

function bahamut.jobUtils.monk.useHundredFists(caster, target, params, action, actionContainer)
    caster.statusEffects.removeStatusEffect(bahamut.statusEffect.SPINNING_HEEL)
    params.statusMagnitude = math.floor(0.33 * params.sourceWeaponDelayMs)
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

function bahamut.jobUtils.monk.useSpinningHeel(caster, target, params, action, actionContainer)
    caster.statusEffects.removeStatusEffect(bahamut.statusEffect.HUNDRED_FISTS)
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

function bahamut.jobUtils.monk.useFistsOfWind(caster, target, params, action, actionContainer)
    bahamut.classUtils.pugilist.useFistsStance(
        caster, target, params, action, actionContainer,
        bahamut.statusEffect.FISTS_OF_WIND,
        { bahamut.statusEffect.FISTS_OF_FIRE, bahamut.statusEffect.FISTS_OF_EARTH })
end

function bahamut.jobUtils.monk.useShoulderTackle(caster, target, params, action, actionContainer)
    if not target.enmityContainer.hasEnmityForTarget(caster) then
        params.statusChance = 0.50
    end

    -- The tackle hits like a weaponskill at the reference potency.
    action.formula = { kind = 'weaponskill', potency = 1.0 }
    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

function bahamut.jobUtils.monk.useDragonKick(caster, target, params, action, actionContainer)
    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)

    if action.hasLanded() and action.hitNum == 1 then
        action.tryStatus(caster, target, params, actionContainer, true)
    end
end

-- A Fists stance costs MP every tick and drops when the MP is short.
function bahamut.jobUtils.monk.payFistsUpkeep(owner, effect)
    local cost = 28
    if owner.hasItemEquippedInSlot(bahamut.item.TEMPLE_CYCLAS, bahamut.equipmentSlot.BODY) then
        cost = 25
    end

    local mp = owner.getMP()
    if mp < cost then
        owner.statusEffects.removeStatusEffect(effect)
        return
    end

    owner.setMP(mp - cost)
end

return bahamut.jobUtils.monk
