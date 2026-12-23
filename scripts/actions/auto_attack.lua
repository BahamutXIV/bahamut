-----------------------------------
-- Auto-Attack Default Handler
-----------------------------------

local commandObject = {}

-- Unarmed swings use this weapon damage; an equipped weapon dispatches its own.
local baseWeaponDamage = 7
local defaultDelaySeconds = 3.0
local defaultMobDelaySeconds = 4.2

local npcActorIdFloor = 0x40000000

-- A player swing reads its attacker stats from the dispatch; a missing one is
-- a dispatch bug and fails here instead of swinging with a made-up value.
local function dispatched(command, key)
    local value = tonumber(command[key])
    assert(value ~= nil, 'auto-attack dispatch is missing ' .. key)
    return value
end

local function autoAttackMultiplier(playerSide, notorious)
    local settings = bahamut and bahamut.settings and bahamut.settings.main
    if type(settings) ~= 'table' then
        return 1.0
    end

    local key = 'MOB_AUTO_ATTACK_MULT'
    if playerSide then
        key = 'PLAYER_AUTO_ATTACK_MULT'
    elseif notorious then
        key = 'NM_AUTO_ATTACK_MULT'
    end

    local value = tonumber(settings[key]) or 1.0
    if value < 0 then
        return 1.0
    end

    return value
end

local function delaySeconds(delayMs, fallback)
    local ms = tonumber(delayMs) or 0
    if ms <= 0 then
        return fallback
    end

    return ms / 1000
end

-- HIT_COUNT adds supplemental hits beyond the weapon's base frequency.
local function swingCount(source, command)
    local extraHits = tonumber(source.getMod(bahamut.modifier.HIT_COUNT)) or 0
    local baseHits = math.max(1, math.floor(tonumber(command.sourceWeaponFrequency) or 1))
    return baseHits + math.max(0, math.floor(extraHits))
end

-- A defenseCommand rolls parry or block after the hit roll; a defended
-- hit skips the crit roll. A forced crit still has to land the hit.
local function rollDamage(base, command, hitOptions, critOptions, potencyMultiplier, defenseCommand, forceCrit, affinity)
    -- Decoy forces every swing of the action to miss without a hit roll.
    if (tonumber(command.targetForcedMiss) or 0) ~= 0 then
        return 0, false, 0
    end

    local hitRoll = math.random()
    if hitRoll >= bahamut.combat.physicalHitRate.calculate(command.sourceAccuracy, command.targetEvasion, hitOptions) then
        if (tonumber(command.targetFeatherfoot) or 0) ~= 0 then
            return 0, false, 4, math.min(9999, math.max(0, math.floor(base)))
        end

        return 0, false, 0
    end

    local parryBlock = bahamut.combat.parryBlock
    local defense = parryBlock.NONE
    if defenseCommand ~= nil then
        defense = parryBlock.roll(defenseCommand, critOptions.attackerLevel, critOptions.defenderLevel)
    end

    local dev = bahamut.combat.physicalDamage.variance(math.random())
    local amount = bahamut.combat.physicalDamage.defend(base * dev, command.targetDefense, command.targetVitality,
        critOptions.attackerLevel, critOptions.defenderLevel, hitOptions.defenderIsMob, command.targetClassId)
    if affinity ~= nil then
        amount = math.max(1, math.floor(amount * affinity))
    end

    local wasCrit = false
    local mitigated = 0
    local aegis = defense == parryBlock.BLOCK and (tonumber(command.targetAegisBoon) or 0) ~= 0
    if aegis then
        mitigated = math.min(9999, math.max(0, math.floor(amount * (potencyMultiplier or 1.0) + 0.5)))
        return 0, false, defense, mitigated
    end

    if defense ~= parryBlock.NONE then
        amount = parryBlock.defendedDamage(amount, defense,
            (critOptions.attackerLevel or 1) - (critOptions.defenderLevel or 1),
            tonumber(defenseCommand.targetBlock) or 0,
            parryBlock.vitalityOffset(defenseCommand, critOptions.defenderLevel))
    else
        wasCrit = forceCrit == true
        if not wasCrit then
            local critRoll = math.random() * 100
            wasCrit = critRoll < bahamut.combat.criticalHitRate.calculate(critOptions.attackerRating, critOptions.defenderEvasion, critOptions)
        end

        if wasCrit then
            amount = amount * bahamut.combat.criticalHitRate.damageMultiplier(critOptions.attackerLevel, critOptions.defenderLevel, critOptions)
        end
    end

    amount = math.floor(amount * (potencyMultiplier or 1.0) + 0.5)
    if amount < 1 then
        amount = 1
    end

    return amount, wasCrit, defense
end

-- The third argument is 1 for a crit, or the parry/block result code.
local function pushSwing(source, target, amount, wasCrit, defense, mitigated, enmityScale)
    local flag = 0
    if defense ~= nil and defense ~= 0 then
        flag = defense
    elseif wasCrit then
        flag = 1
    end

    if mitigated ~= nil then
        source:pushActionResult(target.actorId, amount, flag, false, 1, mitigated)
    elseif enmityScale ~= nil and enmityScale ~= 1 then
        source:pushActionResult(target.actorId, amount, flag, false, enmityScale)
    else
        source:pushActionResult(target.actorId, amount, flag)
    end
end

local function critOptionsFromCommand(command, attackerLevel, defenderLevel, defenderIsMob)
    return
    {
        attackerIsNotorious = (tonumber(command.sourceIsNotorious) or 0) ~= 0,
        defenderIsPlayer = not defenderIsMob,
        attackerRating = command.sourceCritRating or 0,
        defenderEvasion = command.targetCritEvasion or 0,
        attackerLevel = attackerLevel,
        defenderLevel = defenderLevel,
        attackerCritPower = command.sourceCritPower or 0,
        defenderCritResilience = command.targetCritResilience or 0,
    }
end

function commandObject.onBattleCommand(source, target, command)
    local level = dispatched(command, 'sourceLevel')
    local strength = dispatched(command, 'sourceStrength')
    for _, key in ipairs({ 'sourceVitality', 'sourceDexterity', 'sourceIntelligence', 'sourceMind', 'sourcePiety' }) do
        dispatched(command, key)
    end

    local weaponDamage = tonumber(command.sourceWeaponDamagePower) or 0
    if command.sourceWeaponDisabled == 1 then
        weaponDamage = 0
    elseif weaponDamage < 1 then
        weaponDamage = baseWeaponDamage
    end

    local delay = delaySeconds(command.sourceWeaponDelayMs, defaultDelaySeconds)
    local physicalDamage = bahamut.combat.physicalDamage
    local defenderLevel = command.targetLevel or level
    -- The attack scale raises the Attack value ahead of the stat ratio, so the
    -- base is rebuilt whenever a miss drops the scale mid-action.
    local function baseFor(attackScale)
        local sourceAttack, attackModifier = bahamut.actions.scaleAttack(command, attackScale)

        return physicalDamage.autoAttackRaw(
            weaponDamage,
            delay,
            physicalDamage.statRatio(strength, sourceAttack, attackModifier, level,
                {
                    classId = command.sourceClassId,
                    attributes =
                    {
                        vitality = command.sourceVitality,
                        dexterity = command.sourceDexterity,
                        intelligence = command.sourceIntelligence,
                        mind = command.sourceMind,
                        piety = command.sourcePiety,
                    },
                    weaponDps = weaponDamage / delay,
                }),
            physicalDamage.levelFactor(level, defenderLevel))
    end

    local attackScale = bahamut.actions.physicalAttackScale(source, command)
    local base = baseFor(attackScale)
    local hitOptions =
    {
        attackerIsPlayer = true,
        defenderIsMob = target.actorId >= npcActorIdFloor,
        attackerLevel = level,
        defenderLevel = defenderLevel,
        attackerDexterity = command.sourceDexterity,
        attackerClassId = command.sourceClassId,
    }
    local critOptions = critOptionsFromCommand(command, level, defenderLevel, hitOptions.defenderIsMob)
    local forceCrit = bahamut.actions.guaranteedCrit(source, command)
    local element
    local stanceElements =
    {
        { bahamut.statusEffect.FISTS_OF_FIRE,  bahamut.element.FIRE },
        { bahamut.statusEffect.FISTS_OF_WIND,  bahamut.element.WIND },
        { bahamut.statusEffect.FISTS_OF_EARTH, bahamut.element.EARTH },
    }
    for _, stance in ipairs(stanceElements) do
        if source.statusEffects.getStatusEffect(stance[1]) ~= nil then
            element = stance[2]
            break
        end
    end

    local affinity
    if element ~= nil and hitOptions.defenderIsMob then
        local affinities = command.targetElementalAffinity or {}
        affinity = math.max(0, tonumber(affinities[element - bahamut.element.FIRE + 1]) or 1)
    end

    for _ = 1, swingCount(source, command) do
        local amount, wasCrit = rollDamage(base, command, hitOptions, critOptions,
            autoAttackMultiplier(true), nil, forceCrit, affinity)
        -- A missed swing drops the attack scale for the rest of the action and
        -- the native tick; auto-attack hits add no stack.
        if amount == 0 and attackScale ~= 1 then
            bahamut.actions.physicalMiss(source)
            attackScale = 1
            base = baseFor(attackScale)
        end

        pushSwing(source, target, amount, wasCrit, nil, nil, bahamut.actions.autoAttackEnmityScale(source))
    end
end

function commandObject.onMobBattleCommand(source, target, command)
    local attackerLevel = command.sourceLevel or 1
    local defenderLevel = command.targetLevel or attackerLevel
    local physicalDamage = bahamut.combat.physicalDamage
    local base = physicalDamage.mobAutoAttackRaw(
        attackerLevel,
        command.sourceCombatDamageMultiplier or 1,
        delaySeconds(command.sourceWeaponDelayMs, defaultMobDelaySeconds),
        physicalDamage.levelFactor(attackerLevel, defenderLevel))
    local hitOptions =
    {
        attackerIsPlayer = false,
        evadeBuff = tonumber(command.targetRawEvadeRate) or 0,
        defenderIsMob = target.actorId >= npcActorIdFloor,
        attackerLevel = attackerLevel,
        defenderLevel = defenderLevel,
    }
    -- Only players parry or block.
    local defenseCommand = nil
    if not hitOptions.defenderIsMob then
        defenseCommand = command
    end

    local amount, wasCrit, defense, mitigated = rollDamage(base, command, hitOptions,
        critOptionsFromCommand(command, attackerLevel, defenderLevel, hitOptions.defenderIsMob),
        autoAttackMultiplier(false, (tonumber(command.sourceIsNotorious) or 0) ~= 0), defenseCommand)
    pushSwing(source, target, amount, wasCrit, defense, mitigated)
end

return commandObject
