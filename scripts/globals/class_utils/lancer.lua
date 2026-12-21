-----------------------------------
-- Lancer Class Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.classUtils = bahamut.classUtils or {}
bahamut.classUtils.lancer = bahamut.classUtils.lancer or {}

local rules = require('globals/action_rules')
local registration = rules.begin('globals/class_utils/lancer')

function bahamut.classUtils.lancer.removeSurgeRange(caster, firstId, lastId, actionContainer, messageId, stopAfterFirst)
    local found = false

    for statusId = firstId, lastId do
        if actionContainer == nil then
            caster.statusEffects.removeStatusEffect(statusId)
        else
            local effect = caster.statusEffects.getStatusEffect(statusId)

            if effect ~= nil then
                caster.statusEffects.removeStatusEffect(effect, actionContainer, messageId)
                found = true

                if stopAfterFirst then
                    return true
                end
            end
        end
    end

    return found
end

-- Power Surge: the attack bonus of each stage, the defense every stage costs,
-- and the weaponskill or Jump count that moves a stage up. The status carries
-- its attack bonus as its magnitude and counts actions in its extra field;
-- tier belongs to the Enhanced Power Surge marker.
local POWER_SURGE_DEFENSE = 158
local POWER_SURGE_TRAIT_SCALE = 1.1
local POWER_SURGE_SECONDS = 60

-- Built on call so this file loads without the status ids.
local function powerSurgeStageList()
    return
    {
        { id = bahamut.statusEffect.POWER_SURGE_I,   attack = 115, actionsToNext = 4 },
        { id = bahamut.statusEffect.POWER_SURGE_II,  attack = 231, actionsToNext = 10 },
        { id = bahamut.statusEffect.POWER_SURGE_III, attack = 346 },
    }
end

local function powerSurgeAttack(caster, stage)
    local attack = powerSurgeStageList()[stage].attack
    if caster.hasTrait(bahamut.trait.ENHANCED_POWER_SURGE) then
        attack = math.floor(attack * POWER_SURGE_TRAIT_SCALE)
    end

    return attack
end

function bahamut.classUtils.lancer.gainPowerSurge(owner, effect)
    owner.addMod(bahamut.modifier.ATTACK, effect.getMagnitude())
    owner.subtractMod(bahamut.modifier.DEFENSE, POWER_SURGE_DEFENSE)
end

function bahamut.classUtils.lancer.losePowerSurge(owner, effect)
    owner.subtractMod(bahamut.modifier.ATTACK, effect.getMagnitude())
    owner.addMod(bahamut.modifier.DEFENSE, POWER_SURGE_DEFENSE)
end

function bahamut.classUtils.lancer.usePowerSurge(caster, target, params, action, actionContainer)
    bahamut.classUtils.lancer.removeSurgeRange(
        caster, bahamut.statusEffect.LIFE_SURGE_I, bahamut.statusEffect.LIFE_SURGE_III)

    local buff = caster.statusEffects.getStatusEffect(bahamut.statusEffect.POWER_SURGE_I) or
        caster.statusEffects.getStatusEffect(bahamut.statusEffect.POWER_SURGE_II) or
        caster.statusEffects.getStatusEffect(bahamut.statusEffect.POWER_SURGE_III)

    if buff ~= nil then
        caster.statusEffects.removeStatusEffect(
            buff, actionContainer, bahamut.gameMessage.EFFECT_CONSUMED)
    else
        -- A stage past its end is hidden from the lookup but still held until the sweep.
        bahamut.classUtils.lancer.removeSurgeRange(
            caster, bahamut.statusEffect.POWER_SURGE_I, bahamut.statusEffect.POWER_SURGE_III)
        params.statusMagnitude = powerSurgeAttack(caster, 1)
        action.doAction(caster, target, params, actionContainer)
        action.tryStatus(caster, caster, params, actionContainer, true)
    end
end

function bahamut.classUtils.lancer.useLifeSurge(caster, target, params, action, actionContainer)
    bahamut.classUtils.lancer.removeSurgeRange(
        caster, bahamut.statusEffect.POWER_SURGE_I, bahamut.statusEffect.POWER_SURGE_III)

    local removeId = 0
    local hasLifeSurge = true
    -- The status ID carries rank; tier carries the enhanced trait.
    if caster.statusEffects.hasStatusEffect(bahamut.statusEffect.LIFE_SURGE_I) then
        removeId = bahamut.statusEffect.LIFE_SURGE_I
        params.statusId = bahamut.statusEffect.LIFE_SURGE_II
        params.statusTier = caster.statusEffects.getStatusEffect(removeId).getTier()
    elseif caster.statusEffects.hasStatusEffect(bahamut.statusEffect.LIFE_SURGE_II) then
        removeId = bahamut.statusEffect.LIFE_SURGE_II
        params.statusId = bahamut.statusEffect.LIFE_SURGE_III
        params.statusTier = caster.statusEffects.getStatusEffect(removeId).getTier()
    elseif caster.statusEffects.hasStatusEffect(bahamut.statusEffect.LIFE_SURGE_III) then
        local effect = caster.statusEffects.getStatusEffect(bahamut.statusEffect.LIFE_SURGE_III)
        -- A restored status holds only its remaining time, so a refresh sets the full one.
        effect.setDuration(params.statusDuration)
        effect.refreshTime()
        params.statusId = bahamut.statusEffect.LIFE_SURGE_III
    else
        hasLifeSurge = false
        -- A stage past its end is hidden from the lookup but still held until the sweep.
        bahamut.classUtils.lancer.removeSurgeRange(
            caster, bahamut.statusEffect.LIFE_SURGE_I, bahamut.statusEffect.LIFE_SURGE_III)
    end

    if removeId ~= 0 then
        caster.statusEffects.replaceEffect(
            caster.statusEffects.getStatusEffect(removeId),
            params.statusId,
            params.statusTier,
            params.statusMagnitude,
            params.statusDuration)
    end

    action.doAction(caster, target, params, actionContainer)
    if not hasLifeSurge then
        action.tryStatus(caster, caster, params, actionContainer, true)
    end
end

function bahamut.classUtils.lancer.useDreadSpike(caster, target, params, action, actionContainer)
    if bahamut.classUtils.lancer.removeSurgeRange(
            caster,
            bahamut.statusEffect.POWER_SURGE_I,
            bahamut.statusEffect.LIFE_SURGE_III,
            actionContainer,
            bahamut.gameMessage.EFFECT_CONSUMED,
            true) then
        params.statusTier = 2
    end

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

function bahamut.classUtils.lancer.applyInvigorate(caster, params)
    if caster.hasTrait(bahamut.trait.ENHANCED_INVIGORATE) then
        params.statusDuration = params.statusDuration + 15
    end

    local magnitude = 100

    if caster.hasItemEquippedInSlot(bahamut.item.DRACHEN_MAIL, bahamut.equipmentSlot.BODY) then
        magnitude = 120
    end

    params.statusMagnitude = magnitude
end

-- Keen Flurry cuts the next weaponskill's recast, all of it at tier 2.
local function useKeenFlurry(source, _command, params, _state, container, commandType)
    if commandType ~= bahamut.commandType.WEAPONSKILL then
        return
    end

    local flurry = rules.heldStatus(source, bahamut.statusEffect.KEEN_FLURRY)
    if flurry ~= nil then
        local cut = rules.num(flurry.getTier(), 1) == 2 and 1 or 0.5
        params.recastTimeMs = rules.num(params.recastTimeMs, 0) * (1 - cut)
        rules.expire(source, flurry, container)
    end
end

-- Blood for Blood trades 10 % of current HP for a stronger weaponskill.
local function useBloodForBlood(source, command, _params, state, container, commandType)
    if commandType ~= bahamut.commandType.WEAPONSKILL then
        return
    end

    local blood = rules.heldStatus(source, bahamut.statusEffect.BLOOD_FOR_BLOOD)
    if blood ~= nil then
        state.amountScale = rules.num(blood.getTier(), 1) == 2 and 1.125 or 1.10
        -- An area weaponskill runs once per target; the HP is paid once.
        if rules.num(command.aoeTargetIndex, 0) <= 1 then
            local cost = math.floor(rules.num(source.getHP(), 0) * 0.10)
            if cost > 0 then
                source.delHP(cost, container)
            end

            rules.expire(source, blood, container)
        end
    end
end

-- Each weaponskill or Jump refreshes Power Surge and counts toward the next stage.
local function usePowerSurgeStage(source, command, params, _state, _container, commandType)
    if commandType ~= bahamut.commandType.WEAPONSKILL and params.id ~= bahamut.action.JUMP then
        return
    end

    -- An area weaponskill runs once per target; it counts once.
    if rules.num(command.aoeTargetIndex, 0) > 1 then
        return
    end

    local stages = powerSurgeStageList()
    for stage, row in ipairs(stages) do
        local surge = rules.heldStatus(source, row.id)
        if surge ~= nil then
            local count = rules.num(surge.getExtra(), 0) + 1
            if row.actionsToNext ~= nil and count >= row.actionsToNext then
                source.statusEffects.replaceEffect(
                    surge, stages[stage + 1].id, surge.getTier(), powerSurgeAttack(source, stage + 1), POWER_SURGE_SECONDS)
            else
                if row.actionsToNext ~= nil then
                    surge.setExtra(count)
                end

                surge.setDuration(POWER_SURGE_SECONDS)
                surge.refreshTime()
            end

            return
        end
    end
end

registration.add('playerCommandStart', 20, 'lancer.keenFlurry', useKeenFlurry)
registration.add('playerCommandStart', 30, 'lancer.bloodForBlood', useBloodForBlood)
registration.add('playerCommandStart', 60, 'lancer.powerSurge', usePowerSurgeStage)

registration.commit()

return bahamut.classUtils.lancer
