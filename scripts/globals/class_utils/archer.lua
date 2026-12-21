-----------------------------------
-- Class Utilities: Archer
-----------------------------------

bahamut = bahamut or {}
bahamut.classUtils = bahamut.classUtils or {}

bahamut.classUtils.archer = bahamut.classUtils.archer or {}

local rules = require('globals/action_rules')
local registration = rules.begin('globals/class_utils/archer')

function bahamut.classUtils.archer.removePriorSong(caster, target, statusIds)
    for _, statusId in ipairs(statusIds) do
        local song = target.statusEffects.getStatusEffect(statusId)
        if song and song.getSource() == caster.actorId then
            target.statusEffects.removeStatusEffect(song)
            return song
        end
    end
end

function bahamut.classUtils.archer.useRefill(caster, target, params, action, actionContainer)
    -- Arrows are not restocked: the action resolves with a 0 row.
    action.doActionNoDamage(caster, target, params, actionContainer)
end

function bahamut.classUtils.archer.applyRagingStrike(caster, params)
    params.statusMagnitude = 100
    if caster.hasTrait(bahamut.trait.ENHANCED_RAGING_STRIKE) then
        params.statusMagnitude = params.statusMagnitude * 1.5
    end
end

function bahamut.classUtils.archer.useRagingStrike(caster, target, params, action, actionContainer)
    local buff = caster.statusEffects.getStatusEffect(bahamut.statusEffect.RAGING_STRIKE2)

    if buff ~= nil then
        if caster.isPlayer == false then
            caster.statusEffects.removeStatusEffect(buff.getStatusEffectId())
        else
            caster.statusEffects.removeStatusEffect(buff, actionContainer, bahamut.gameMessage.EFFECT_CONSUMED)
        end
    else
        action.doAction(caster, target, params, actionContainer)
        action.tryStatus(caster, caster, params, actionContainer, true)
    end
end

function bahamut.classUtils.archer.useQuellingStrike(caster, target, params, action, actionContainer)
    params.statusMagnitude = 300

    if caster.hasTrait(bahamut.trait.ENHANCED_QUELLING_STRIKE) then
        params.statusMagnitude = params.statusMagnitude * 1.5
    end

    local buff = caster.statusEffects.getStatusEffect(bahamut.statusEffect.RAGING_STRIKE2)

    -- Each Raging Strike stack is worth 100 TP; a mob has no TP to receive.
    if buff ~= nil then
        local stacks = rules.isMobActor(caster) and 0 or rules.num(buff.getExtra(), 0)
        if stacks > 0 then
            caster.addTP(100 * stacks)
        end

        caster.statusEffects.removeStatusEffect(buff)
    end

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

-- Raging Strike (design values): each landed Light Shot adds a stack, up to
-- three, worth +5% physical attack each (x1.5 with Enhanced Raging Strike,
-- which the status carries as magnitude 150). The holder's physical commands
-- generate x1.25 enmity, and a missed physical command resets the stacks while
-- the status stays. Stacks live in the status extra. Mobs keep their own
-- tier-based handling.
local RAGING_STRIKE_MAX_STACKS = 3
local RAGING_STRIKE_ATTACK_PER_STACK = 0.05
local RAGING_STRIKE_ENMITY_SCALE = 1.25

local function ragingStrikeOf(actor)
    if rules.isMobActor(actor) then
        return nil
    end

    return rules.heldStatus(actor, bahamut.statusEffect.RAGING_STRIKE2)
end

registration.add('physicalAttackScale', 10, 'archer.ragingStrike', function(caster)
    local effect = ragingStrikeOf(caster)
    if effect == nil then
        return 1
    end

    local traitScale = rules.num(effect.getMagnitude(), 100) / 100
    return 1 + RAGING_STRIKE_ATTACK_PER_STACK * rules.num(effect.getExtra(), 0) * traitScale
end)

registration.add('physicalMiss', 10, 'archer.ragingStrike', function(caster)
    local effect = ragingStrikeOf(caster)
    if effect ~= nil and rules.num(effect.getExtra(), 0) > 0 then
        effect.setExtra(0)
    end
end)

-- Every hit of a landed Light Shot adds a stack, so Barrage's extra hits count.
registration.add('physicalHit', 10, 'archer.ragingStrike', function(caster, params)
    if params.id ~= bahamut.action.LIGHT_SHOT then
        return
    end

    local hits = math.max(1, math.floor(rules.num(params.numHits, 1) + 0.5))
    local effect = ragingStrikeOf(caster)
    if effect ~= nil then
        effect.setExtra(math.min(RAGING_STRIKE_MAX_STACKS, rules.num(effect.getExtra(), 0) + hits))
    end
end)

registration.add('autoAttackEnmity', 10, 'archer.ragingStrike', function(source)
    return ragingStrikeOf(source) ~= nil and RAGING_STRIKE_ENMITY_SCALE or 1
end)

-- Barrage gives Light Shot its magnitude in hits.
registration.add('playerCommandStart', 10, 'archer.barrage', function(source, _command, params, _state, container)
    if params.id ~= bahamut.action.LIGHT_SHOT then
        return
    end

    local barrage = rules.heldStatus(source, bahamut.statusEffect.BARRAGE)
    if barrage ~= nil then
        params.numHits = math.max(1, rules.num(barrage.getMagnitude(), 1))
        rules.expire(source, barrage, container)
    end
end)

-- Quelling Strike: the holder's next auto-attack or weaponskill generates x0.8
-- enmity. The native command flow adds its TP and ends the status.
local QUELLING_STRIKE_ENMITY_SCALE = 0.8

registration.add('playerCommandStart', 40, 'archer.quellingStrike', function(source, _command, params, _state, _container, commandType)
    if commandType == bahamut.commandType.WEAPONSKILL and rules.heldStatus(source, bahamut.statusEffect.QUELLING_STRIKE) ~= nil then
        params.enmityModifier = rules.num(params.enmityModifier, 1) * QUELLING_STRIKE_ENMITY_SCALE
    end
end)

registration.add('autoAttackEnmity', 20, 'archer.quellingStrike', function(source)
    return rules.heldStatus(source, bahamut.statusEffect.QUELLING_STRIKE) ~= nil and QUELLING_STRIKE_ENMITY_SCALE or 1
end)

-- Raging Strike raises physical enmity.
registration.add('playerCommandStart', 50, 'archer.ragingStrike', function(source, command, params)
    if ragingStrikeOf(source) ~= nil and rules.isPhysicalCommand(command) then
        params.enmityModifier = rules.num(params.enmityModifier, 1) * RAGING_STRIKE_ENMITY_SCALE
    end
end)

registration.commit()

return bahamut.classUtils.archer
