-----------------------------------
-- Action Runtime
-- Runs action hooks at command resolution and writes their results through
-- the battle handles. Area actions currently receive the locked target only.
-- Rules that belong to one class or job are registered with
-- globals/action_rules.lua and consulted here by stage.
-----------------------------------

bahamut = bahamut or {}
bahamut.actions = bahamut.actions or {}

local rules = require('globals/action_rules')

local mobWeaponDelaySeconds = 4.2

-- The registry's helpers resolve through its table at each call, so a reload
-- of globals/action_rules.lua reaches this file without a reload here.
local function num(value, fallback)
    return rules.num(value, fallback)
end

local function isMobTarget(actor)
    return rules.isMobActor(actor)
end

local function isMobActor(actor)
    return rules.isMobActor(actor)
end

local function isPhysicalCommand(command)
    return rules.isPhysicalCommand(command)
end

-- The product of a stage's scale rules: rule(actor, context) returns a number.
local function productStage(name, actor, context)
    local stage = rules.stages[name]
    local scale = 1
    for index = 1, #stage do
        scale = scale * stage[index].rule(actor, context)
    end

    return scale
end

-- Passes a value through a stage's rules: rule(value, actor, context) returns
-- the new value.
local function foldStage(name, value, actor, context)
    local stage = rules.stages[name]
    for index = 1, #stage do
        value = stage[index].rule(value, actor, context)
    end

    return value
end

local function buildParams(command)
    return
    {
        id = num(command.commandId, 0),
        basePotency = num(command.basePotency, 0),
        accuracyModifier = num(command.accuracyModifier, 0),
        aoeRange = num(command.aoeRange, 0),
        aoeMinRange = num(command.aoeMinRange, 0),
        aoeConeAngle = num(command.aoeConeAngle, 0),
        aoeRotateAngle = num(command.aoeRotateAngle, 0),
        aoeTarget = num(command.aoeTarget, 0),
        aoeTargetDistance = num(command.aoeTargetDistance, 0),
        aoeType = num(command.aoeType, 0),
        bonusCritRate = nil,
        critRateBonus = nil,
        castTimeMs = num(command.castTimeMs, 0),
        castType = num(command.castType, 0),
        comboStep = num(command.comboStep, 0),
        comboId1 = num(command.comboId1, 0),
        comboId2 = num(command.comboId2, 0),
        critDamageBonus = nil,
        critDamageModifier = nil,
        enmityModifier = nil,
        isCombo = num(command.isCombo, 0) ~= 0,
        mpCost = num(command.mpCost, 0),
        numHits = math.max(1, math.floor(num(command.numHits, 1) + 0.5)),
        positionBonus = num(command.positionBonus, 0),
        rangeWidth = num(command.rangeWidth, 0),
        recastTimeMs = num(command.recastTimeMs, 0),
        statusChance = num(command.statusChance, 0),
        statusDuration = num(command.statusDuration, 0),
        statusId = num(command.statusId, 0),
        statusMagnitude = nil,
        statusTier = nil,
        actionType = num(command.actionType, 0),
        actionProperty = num(command.actionProperty, 0),
        tpCost = num(command.tpCost, 0),
        sourceLevel = num(command.sourceLevel, 1),
        sourceWeaponDelayMs = num(command.sourceWeaponDelayMs, 0),
        targetLevel = num(command.targetLevel, 1),
        sourceIsNotorious = num(command.sourceIsNotorious, 0) ~= 0,
        targetCount = num(command.targetCount, 0),
        targetHasSourceEnmity = num(command.targetHasSourceEnmity, 0) ~= 0,
        targetIsAttackingSource = num(command.targetIsAttackingSource, 0) ~= 0,
    }
end

-- The Attack value and the Attack modifier scale together; a missing Attack
-- value stays missing.
local function scaleAttack(command, attackScale)
    local sourceAttack = tonumber(command.sourceAttack)
    if sourceAttack ~= nil then
        sourceAttack = sourceAttack * attackScale
    end

    return sourceAttack, num(command.sourceAttackModifier, 0) * attackScale
end

local function physicalAttackScale(caster, command)
    return productStage('physicalAttackScale', caster, command)
end

-- A physical command that misses.
local function physicalMiss(caster)
    local stage = rules.stages.physicalMiss
    for index = 1, #stage do
        stage[index].rule(caster)
    end
end

-- A physical command that lands.
local function physicalHit(caster, params)
    local stage = rules.stages.physicalHit
    for index = 1, #stage do
        stage[index].rule(caster, params)
    end
end

-- Dispatch sets the Blindside force.
local function guaranteedCrit(caster, command)
    if num(command.sourceForcedCritical, 0) ~= 0 then
        return true
    end

    local stage = rules.stages.forcedCrit
    for index = 1, #stage do
        if stage[index].rule(caster, command) then
            return true
        end
    end

    return false
end

-- Player auto-attacks run outside actions.run and consult the same stages.
bahamut.actions.physicalAttackScale = physicalAttackScale
bahamut.actions.scaleAttack = scaleAttack
bahamut.actions.physicalMiss = physicalMiss
bahamut.actions.guaranteedCrit = guaranteedCrit
function bahamut.actions.autoAttackEnmityScale(source)
    return productStage('autoAttackEnmity', source)
end

-- The summed crit rating of the holder's ramping effects. Curaga reads it in
-- every member's dispatch, which are all staged before any heal applies and
-- consumes the effect.
function bahamut.actions.critRampRating(caster)
    local rating = 0
    local stage = rules.stages.critRamp
    for index = 1, #stage do
        local _, ruleRating = stage[index].rule.read(caster)
        rating = rating + ruleRating
    end

    return rating
end

local function critOptions(command, params, attackerLevel, defenderLevel, target)
    return
    {
        attackerIsNotorious = num(command.sourceIsNotorious, 0) ~= 0,
        defenderIsPlayer = not isMobTarget(target),
        attackerRating = num(command.sourceCritRating, 0),
        defenderEvasion = num(command.targetCritEvasion, 0),
        attackerLevel = attackerLevel,
        defenderLevel = defenderLevel,
        attackerCritPower = num(command.sourceCritPower, 0),
        defenderCritResilience = num(command.targetCritResilience, 0),
        skillBonusCritRate = num(params.bonusCritRate, num(params.critRateBonus, 0)),
        skillCritDamageModifier = params.critDamageModifier,
        skillCritDamageBonus = params.critDamageBonus,
    }
end

local function rollPhysicalHit(caster, command, params, target, attackerLevel, defenderLevel)
    local hitOptions =
    {
        attackerIsPlayer = caster.isPlayer ~= false,
        defenderIsMob = isMobTarget(target),
        attackerLevel = attackerLevel,
        defenderLevel = defenderLevel,
        isMeleePhysical = true,
        skillModifier = num(params.accuracyModifier, 0),
        evadeBuff = num(command.targetRawEvadeRate, 0),
        attackerDexterity = num(command.sourceDexterity, nil),
        attackerClassId = num(command.sourceClassId, 0),
    }
    local accuracy = num(command.sourceAccuracy, 0)
    local evasion = num(command.targetEvasion, 0)
    return math.random() < bahamut.combat.physicalHitRate.calculate(accuracy, evasion, hitOptions)
end

local function rollCrit(command, params, attackerLevel, defenderLevel, target)
    local options = critOptions(command, params, attackerLevel, defenderLevel, target)
    return math.random() * 100 < bahamut.combat.criticalHitRate.calculate(
        options.attackerRating, options.defenderEvasion, options)
end

-- Player weaponskill and ability raw damage from the dispatched weapon. A
-- weaponskill takes its potency percent (100 is the reference swing) and keys
-- off weapon DPS. An auto-attack swing takes the same percent as a multiplier
-- and keys off weapon damage.
local function playerPhysicalRaw(command, kind, potency, attackerLevel, defenderLevel, attackScale)
    local physicalDamage = bahamut.combat.physicalDamage
    local delayMs = num(command.sourceWeaponDelayMs, 0)
    local delaySeconds = 3
    if delayMs > 0 then
        delaySeconds = delayMs / 1000
    end

    -- A player physical command reads its attacker stats from the dispatch; a
    -- missing one is a dispatch bug and fails here.
    for _, key in ipairs(
        { 'sourceStrength', 'sourceVitality', 'sourceDexterity', 'sourceIntelligence', 'sourceMind',
            'sourcePiety',
        }) do
        assert(command[key] ~= nil, 'physical dispatch is missing ' .. key)
    end

    local strength = num(command.sourceStrength, 0)

    local isWeaponskill = kind == 'weaponskill'
    -- A bow's ammunition adds to the weapon damage of its weaponskills only.
    local weaponDamage = num(command.sourceWeaponDamagePower, 0)
    if isWeaponskill then
        weaponDamage = weaponDamage + num(command.sourceWeaponAmmoDamagePower, 0)
    end

    -- The attack scale applies to the Attack value before the stat ratio caps.
    attackScale = attackScale or 1
    local sourceAttack, attackModifier = scaleAttack(command, attackScale)

    local statRatio = physicalDamage.statRatio(
        strength, sourceAttack, attackModifier, attackerLevel,
        {
            classId = num(command.sourceClassId, 0),
            attributes =
            {
                vitality = command.sourceVitality,
                dexterity = command.sourceDexterity,
                intelligence = command.sourceIntelligence,
                mind = command.sourceMind,
                piety = command.sourcePiety,
            },
            weaponDps = weaponDamage / delaySeconds,
            weaponskill = isWeaponskill,
        })
    local levelFactor = physicalDamage.levelFactor(attackerLevel, defenderLevel)

    if isWeaponskill then
        return physicalDamage.weaponskillRaw(weaponDamage, delaySeconds, potency, statRatio, levelFactor)
    end

    return physicalDamage.autoAttackRaw(weaponDamage, delaySeconds, statRatio, levelFactor) * potency / 100
end

-- A mob TP move swings a level weapon of (7 + level) * combat_dmg_mult at the
-- mob swing delay, scaled by its row potency. Mobs read a stat ratio of 1.
local function mobWeaponskillRaw(command, potency, attackerLevel, defenderLevel)
    local physicalDamage = bahamut.combat.physicalDamage
    local delayMs = num(command.sourceWeaponDelayMs, 0)
    local delaySeconds = mobWeaponDelaySeconds
    if delayMs > 0 then
        delaySeconds = delayMs / 1000
    end

    local weaponDamage = (7 + math.max(attackerLevel, 1)) * num(command.sourceCombatDamageMultiplier, 1)
    return physicalDamage.weaponskillRaw(
        weaponDamage, delaySeconds, potency, 1, physicalDamage.levelFactor(attackerLevel, defenderLevel))
end

-- Returns the raw damage before variance and a flat term added after the
-- defender cut, or nil when the command has no weapon model.
local function physicalRaw(caster, command, amount, attackerLevel, defenderLevel, formula, attackScale)
    local commandType = num(command.commandType, 0)
    local isWeaponskill = commandType == bahamut.commandType.WEAPONSKILL
    if isMobActor(caster) then
        -- A mob physical move swings the mob weapon whether its row is typed as
        -- a weaponskill or an ability. The mob dispatch always carries the
        -- weapon delay and damage multiplier; a command without either keeps
        -- the flat amount.
        local hasMobWeapon = command.sourceCombatDamageMultiplier ~= nil or num(command.sourceWeaponDelayMs, 0) > 0
        if isWeaponskill or (commandType == bahamut.commandType.ABILITY and hasMobWeapon) then
            return mobWeaponskillRaw(command, amount, attackerLevel, defenderLevel), 0
        end

        return nil, 0
    end

    local weaponDisabled = num(command.sourceWeaponDisabled, 0) ~= 0
    if num(command.sourceWeaponDamagePower, 0) <= 0 and not weaponDisabled then
        return nil, 0
    end

    if formula ~= nil then
        local raw = playerPhysicalRaw(command, formula.kind, formula.potency * 100, attackerLevel, defenderLevel, attackScale)
        local flat = 0
        if formula.flatExpectedWeapons ~= nil and not weaponDisabled then
            flat = formula.flatExpectedWeapons * bahamut.combat.expectedWeaponDamage(attackerLevel)
        end

        return raw, flat
    end

    if isWeaponskill then
        return playerPhysicalRaw(command, 'weaponskill', amount, attackerLevel, defenderLevel, attackScale), 0
    end

    return nil, 0
end

-- Commands with no weapon model keep the scripted amount plus 0.36 per ATTACK
-- modifier point.
local function physicalAmount(caster, command, params, target, amount, attackerLevel, defenderLevel, formula)
    local dev = bahamut.combat.physicalDamage.variance(math.random())
    local attackScale = physicalAttackScale(caster, command)
    local raw, flat = physicalRaw(caster, command, amount, attackerLevel, defenderLevel, formula, attackScale)
    if raw == nil then
        local _, attackModifier = scaleAttack(command, attackScale)
        raw = amount + attackModifier * 0.36
    end

    local dealt = bahamut.combat.physicalDamage.defend(
        raw * dev, num(command.targetDefense, 0), num(command.targetVitality, 0),
        attackerLevel, defenderLevel, isMobTarget(target), num(command.targetClassId, 0)) + flat
    local defense = 0
    if caster.isPlayer == false and not isMobTarget(target) and
        (num(command.targetAegisBoon, 0) ~= 0 or
            (num(command.targetForesight, 0) ~= 0 and num(command.targetCanBlock, 0) == 0)) then
        defense = bahamut.combat.parryBlock.roll(command, attackerLevel, defenderLevel)
    end

    if defense == 2 and num(command.targetAegisBoon, 0) ~= 0 then
        return 0, false, defense, math.min(9999, math.max(0, math.floor(dealt + 0.5)))
    end

    if defense ~= 0 then
        dealt = bahamut.combat.parryBlock.defendedDamage(dealt, defense,
            attackerLevel - defenderLevel, num(command.targetBlock, 0),
            bahamut.combat.parryBlock.vitalityOffset(command, defenderLevel))
    end

    local wasCrit = defense == 0 and (guaranteedCrit(caster, command) or
        rollCrit(command, params, attackerLevel, defenderLevel, target))
    if wasCrit then
        local options = critOptions(command, params, attackerLevel, defenderLevel, target)
        dealt = dealt * bahamut.combat.criticalHitRate.damageMultiplier(
            attackerLevel, defenderLevel, options)
    end

    dealt = math.floor(dealt + 0.5)
    if dealt < 1 then
        dealt = 1
    end

    return dealt, wasCrit, defense, 0
end

-- Expected magic ratings differ by who casts and who is hit.
local function magicHitOptions(attackerIsPlayer, defenderIsMob, command)
    return
    {
        attackerIsPlayer = attackerIsPlayer,
        defenderIsMob = defenderIsMob,
        attackerClassId = num(command.sourceClassId, 0),
        defenderClassId = num(command.targetClassId, 0),
    }
end

local function magicAmount(caster, command, params, target, amount, attackerLevel, defenderLevel)
    -- Heals (player targets) bypass here; see doAction player branch.
    local resist = bahamut.combat.magicHitRate.resistRate(
        num(command.sourceMagicAccuracy, 0),
        num(command.targetMagicEvasion, 0),
        attackerLevel, defenderLevel,
        magicHitOptions(not isMobActor(caster), isMobTarget(target), command))
    local tier, mult = bahamut.combat.magicHitRate.rollResist(resist)
    if tier >= 4 then
        return 0, tier
    end

    local atk = bahamut.combat.magicDamage.attackPower(
        num(command.sourceIntelligence, num(params.intelligence, 0)),
        num(command.sourceAttackMagicPotency, 0),
        num(command.sourceElementalSkill, 0), attackerLevel, productStage('magicBaseScale', caster, command))
    atk = foldStage('magicAttackPower', atk, caster, command)

    -- Defender magic resistance (modifier 72) is separate from family affinity.
    local def = bahamut.combat.magicDamage.defensePower(0, num(command.targetMagicResistance, 0))
    -- A spell without its own stat pairs weights INT x0.5, the
    -- Thaumaturge Fire pair.
    local statWeights = params.statWeights
    if statWeights == nil and num(command.commandType, 0) == bahamut.commandType.SPELL then
        statWeights = { intelligence = 0.5 }
    end

    local dealt = bahamut.combat.magicDamage.calculate(
        amount * mult, atk, def, attackerLevel, defenderLevel, isMobActor(caster),
        num(command.sourceClassId, 0) > 0 and num(command.sourceClassId, 0) or nil,
        {
            statWeights = statWeights,
            statsOnly = params.statsOnly,
            attributes =
            {
                intelligence = command.sourceIntelligence,
                mind = command.sourceMind,
                piety = command.sourcePiety,
            },
        })
    local element = num(params.actionProperty, 0)
    if isMobTarget(target) and num(command.commandType, 0) == bahamut.commandType.SPELL and
        element >= bahamut.element.FIRE and element <= bahamut.element.WATER then
        -- The race's authored percentage modifies attack spells by element.
        local affinities = command.targetElementalAffinity or {}
        dealt = math.max(0, math.floor(dealt * num(affinities[element - bahamut.element.FIRE + 1], 1)))
    end

    return dealt, tier
end

local function magicHealAmount(amount)
    local dev = bahamut.combat.magicDamage.healVariance()
    local dealt = math.floor(amount * dev + 0.5)
    if dealt < 1 then
        dealt = 1
    end

    return dealt
end

local function emitEnmity(source, target, action, params)
    local enmity = num(action.enmity, 0)
    if enmity <= 0 then
        return
    end

    enmity = foldStage('enmity', enmity * num(params.enmityModifier, 1), source, params)

    local holder = target.enmityContainer
    if holder == nil then
        return
    end

    holder.addBaseEnmity(num(target.actorId, 0), num(source.actorId, 0), math.floor(enmity + 0.5))
end

local function makeAction(source, target, command, params, state)
    local action =
    {
        amount = nil,
        amountMitigated = nil,
        -- A script sets { kind = 'auto' or 'weaponskill', potency, flatExpectedWeapons }
        -- to price its damage from the dispatched weapon instead of the flat amount.
        formula = nil,
        enmity = 0,
        hitNum = 1,
        -- Server-projected hit direction (Front=1,Right=2,Rear=4,Left=8)
        -- for positional follow-ups such as Sucker Punch MP return.
        param = num(command.hitDirection, 1),
    }

    local function pushResult(caster, actionTarget, amount, crit, hpAbsorb, hit)
        if state.defense ~= nil and state.defense ~= 0 then
            caster:pushActionResult(num(actionTarget.actorId, 0), amount, state.defense, false,
                num(params.enmityModifier, 1), state.mitigated or 0)
        elseif num(command.gladiatorStatus, 0) == 1 then
            -- Closed FinishActionStatus presents the full status-sheet id.
            caster:pushActionResult(num(actionTarget.actorId, 0), 0, 0, false,
                bahamut.hitEffect.STATUS_EFFECT_TYPE + num(params.statusId, 0), 30101, action.param, 1, 1, 1)
        elseif num(command.gigantoadBehavior, 0) == 1 then
            caster:pushActionResult(num(actionTarget.actorId, 0), amount, crit or 0, hpAbsorb or false,
                state.noDamage and 1610612736 or 0, state.noDamage and 0 or (state.crit and 30302 or (state.landed and 30301 or 30311)),
                action.param, hit or 1, state.noDamage and 1 or 0, state.landed and 1 or 0,
                num(params.enmityModifier, 1))
        else
            caster:pushActionResult(num(actionTarget.actorId, 0), amount, crit or 0, hpAbsorb or false,
                num(params.enmityModifier, 1))
        end
    end
    action.targetFacingGazeSource = num(command.targetFacingGazeSource, 0) == 1
    -- Decoy: this victim's hostile action is a forced miss with no rider.
    local forcedMiss = num(command.targetForcedMiss, 0) ~= 0

    local function pushForcedMiss(caster, actionTarget)
        state.noDamage = false
        state.landed = false
        state.crit = false
        action.amount = 0
        if isPhysicalCommand(command) then
            physicalMiss(caster)
        end

        caster:pushActionResult(num(actionTarget.actorId, 0), 0, 0, false, num(params.enmityModifier, 1))
    end
    function action.gazeAvoided()
        if params.sourceIsNotorious then
            return false
        end

        -- A gaze comes from a mob and lands on a player.
        local resist = bahamut.combat.magicHitRate.resistRate(num(command.sourceMagicAccuracy, 0),
            num(command.targetMagicEvasion, 0), params.sourceLevel, params.targetLevel,
            magicHitOptions(false, false, command))
        return bahamut.combat.magicHitRate.rollResist(resist) > 0
    end

    function action.hasLanded()
        return state.landed
    end

    -- The ramp is read once per action, so every later check sees the same
    -- effects and rating.
    local function critRampState(caster)
        if state.critRamp == nil then
            local ramp = { rating = 0, held = {} }
            local stage = rules.stages.critRamp
            for index = 1, #stage do
                local rule = stage[index].rule
                local effect, rating = rule.read(caster)
                if effect ~= nil then
                    ramp.held[#ramp.held + 1] = { rule = rule, effect = effect }
                end

                ramp.rating = ramp.rating + rating
            end

            state.critRamp = ramp
        end

        return state.critRamp
    end

    local function spendCritRamp(caster, container)
        local ramp = critRampState(caster)
        if not ramp.spent then
            ramp.spent = true
            for index = 1, #ramp.held do
                local entry = ramp.held[index]
                entry.rule.spend(caster, entry.effect, container)
            end
        end
    end

    function action.doAction(caster, actionTarget, params, container)
        state.statusRowPending = false
        state.noDamage = false
        state.landed = false
        state.crit = false
        state.defense = 0
        state.mitigated = 0
        emitEnmity(caster, actionTarget, action, params)
        if forcedMiss and num(caster.actorId, -1) ~= num(actionTarget.actorId, -2) and
            (num(action.amount, nil) ~= nil or num(command.gladiatorStatus, 0) == 1) then
            pushForcedMiss(caster, actionTarget)
            return false
        end

        if num(command.gladiatorStatus, 0) == 1 then
            state.noDamage = true
            state.landed = true
            action.amount = 0
            local applied = action.tryStatus(caster, actionTarget, params, container, true)
            pushResult(caster, actionTarget, 0, 0)
            return applied
        end

        local amount = num(action.amount, nil)
        if amount ~= nil and state.amountScale ~= nil then
            amount = amount * state.amountScale
        end

        if amount == nil then
            -- A status-only action shows its row once tryStatus lands the status.
            state.statusRowPending = true
            return
        end

        action.amount = 0
        -- Self-target healing skips hit, variance, and defense mitigation.
        local isSelf = num(caster.actorId, -1) == num(actionTarget.actorId, -2)
        local isHostile = isMobActor(caster) or isMobTarget(actionTarget)
        local actionType = num(command.actionType, 0)
        local isMagic = actionType == bahamut.actionType.MAGIC or num(command.commandType, 0) == bahamut.commandType.SPELL
        -- Healing is an action type, independent of the recipient's actor-id range.
        local isHeal = actionType == bahamut.actionType.HEAL or (not isHostile and isMagic)
        if isHeal then
            local isSpell = num(command.commandType, 0) == bahamut.commandType.SPELL
            if params.exactHeal then
                state.crit = params.healCrit == true
                if state.crit and isSpell then
                    spendCritRamp(caster, container)
                end
            else
                if not isSelf then
                    amount = magicHealAmount(amount)
                end

                local rating = isSpell and critRampState(caster).rating or 0
                local crit = bahamut.combat.magicDamage.healCrit(caster, nil, rating)
                if crit > 1 then
                    amount = math.floor(amount * crit)
                    state.crit = true
                    if isSpell then
                        spendCritRamp(caster, container)
                    end
                end

                amount = foldStage('healAmount', amount, caster, command)
            end
        end

        if isSelf then
            state.landed = true
            -- A positive self heal never rounds to a zero (Miss) row.
            action.amount = math.floor(amount + 0.5)
            if amount > 0 and action.amount < 1 then
                action.amount = 1
            end

            pushResult(caster, actionTarget, action.amount, state.crit and 1 or 0)
            return
        end

        local attackerLevel = num(command.sourceLevel, 1)
        local defenderLevel = num(command.targetLevel, attackerLevel)
        if isHostile and not isHeal then
            if isMagic then
                local dealt, tier = magicAmount(caster, command, params, actionTarget, amount, attackerLevel,
                    defenderLevel)
                if dealt <= 0 then
                    pushResult(caster, actionTarget, 0, 0)
                    return
                end

                amount = foldStage('spellDamage', dealt, caster, command)

                local isSpell = num(command.commandType, 0) == bahamut.commandType.SPELL
                local ramp = isSpell and critRampState(caster).rating or 0
                local baseBonus = params.bonusCritRate
                if ramp ~= 0 then
                    params.bonusCritRate = num(baseBonus, num(params.critRateBonus, 0)) + ramp
                end

                local crit = rollCrit(command, params, attackerLevel, defenderLevel, actionTarget)
                params.bonusCritRate = baseBonus
                if crit then
                    local options = critOptions(command, params, attackerLevel, defenderLevel, actionTarget)
                    amount = math.floor(amount * bahamut.combat.criticalHitRate.damageMultiplier(
                        attackerLevel, defenderLevel, options) + 0.5)
                    state.crit = true
                    if isSpell then
                        spendCritRamp(caster, container)
                    end
                end
            else
                local function resolvePhysical(input)
                    state.crit, state.defense, state.mitigated = false, 0, 0
                    if not rollPhysicalHit(caster, command, params, actionTarget, attackerLevel, defenderLevel) then
                        if num(command.targetFeatherfoot, 0) ~= 0 then
                            state.defense = 4
                            state.mitigated = math.min(9999, math.max(0, math.floor(input)))
                            command.targetFeatherfoot = 0
                            command.targetRawEvadeRate = 0
                        end

                        return 0, false
                    end

                    local dealt, wasCrit, defense, mitigated = physicalAmount(
                        caster, command, params, actionTarget, input, attackerLevel, defenderLevel, action.formula)
                    state.crit, state.defense, state.mitigated = wasCrit, defense, mitigated
                    if defense == 2 then
                        command.targetAegisBoon = 0
                    elseif defense == 3 and num(command.targetForesight, 0) ~= 0 then
                        command.targetForesight = 0
                        command.targetParry = num(command.targetParry, 0) - 200
                    end

                    return dealt, true
                end

                local hits = math.max(1, math.floor(num(params.numHits, 1) + 0.5))
                if hits > 1 and caster.isPlayer == false and
                    (num(command.targetAegisBoon, 0) ~= 0 or num(command.targetForesight, 0) ~= 0 or
                        num(command.targetFeatherfoot, 0) ~= 0) then
                    -- One-shot defenses resolve each hit, while enmity and landed hooks
                    -- remain once per command and the authored hit count stays immutable.
                    local anyLanded = false
                    for hit = 1, hits do
                        local dealt, landed = resolvePhysical(amount)
                        state.landed = landed
                        anyLanded = anyLanded or landed
                        action.amount = math.floor(dealt + 0.5)
                        pushResult(caster, actionTarget, action.amount, state.crit and 1 or 0, false, hit)
                    end

                    state.landed = anyLanded
                    if anyLanded and caster.onNormalActionHit ~= nil then
                        caster:onNormalActionHit(params.id, num(actionTarget.actorId, 0))
                    end

                    return
                end

                local landed
                amount, landed = resolvePhysical(amount)
                if not landed then
                    physicalMiss(caster)
                    pushResult(caster, actionTarget, 0, 0)
                    return
                end

                physicalHit(caster, params)
            end
        end

        state.landed = true
        if caster.onNormalActionHit ~= nil then
            caster:onNormalActionHit(params.id, num(actionTarget.actorId, 0))
        end

        action.amount = math.floor(amount + 0.5)
        local hits = math.max(1, math.floor(num(params.numHits, 1) + 0.5))
        local critFlag = state.crit and 1 or 0
        for hit = 1, hits do
            pushResult(caster, actionTarget, action.amount, critFlag, false, hit)
        end
    end

    -- suppressLandedRow: the caller pushes its own row when the action lands,
    -- as doStatusAction does with the status row.
    function action.doActionNoDamage(caster, actionTarget, params, container, suppressLandedRow)
        state.noDamage = true
        state.landed = false
        state.crit = false
        action.amount = 0
        local isSelf = num(caster.actorId, -1) == num(actionTarget.actorId, -2)
        if not isSelf then
            emitEnmity(caster, actionTarget, action, params)
        end

        if forcedMiss and not isSelf then
            pushForcedMiss(caster, actionTarget)
            return false
        end

        if num(command.gigantoadBehavior, 0) == 1 then
            state.landed = true
            pushResult(caster, actionTarget, 0, 0)
            return true
        end

        local attackerLevel = num(command.sourceLevel, 1)
        local defenderLevel = num(command.targetLevel, attackerLevel)
        local isHostile = not isSelf and
            (isMobActor(caster) or isMobTarget(actionTarget))
        local isMagic = num(command.actionType, 0) == bahamut.actionType.MAGIC or
            num(command.commandType, 0) == bahamut.commandType.SPELL
        if isHostile then
            if isMagic then
                local resist = bahamut.combat.magicHitRate.resistRate(
                    num(command.sourceMagicAccuracy, 0),
                    num(command.targetMagicEvasion, 0),
                    attackerLevel, defenderLevel,
                    magicHitOptions(not isMobActor(caster), isMobTarget(actionTarget), command))
                local tier = bahamut.combat.magicHitRate.rollResist(resist)
                if tier >= 4 then
                    pushResult(caster, actionTarget, 0, 0)
                    return false
                end
            elseif not rollPhysicalHit(
                    caster, command, params, actionTarget, attackerLevel, defenderLevel) then
                pushResult(caster, actionTarget, 0, 0)
                return false
            end
        end

        state.landed = true
        if not suppressLandedRow then
            pushResult(caster, actionTarget, 0, 0)
        end

        return true
    end

    -- A status-only ability: enmity and the hit roll, then the status chance.
    -- A status that lands shows the status row (the status sheet id with text
    -- 30101, as the selected gladiator Flash does); a miss or a resist shows a
    -- miss row.
    function action.doStatusAction(caster, actionTarget, params, container)
        if not action.doActionNoDamage(caster, actionTarget, params, container, true) then
            return false
        end

        if action.tryStatus(caster, actionTarget, params, container, true) then
            caster:pushActionResult(num(actionTarget.actorId, 0), 0, 0, false,
                bahamut.hitEffect.STATUS_EFFECT_TYPE + num(params.statusId, 0), 30101, action.param, 1, 1, 1)
            return true
        end

        pushResult(caster, actionTarget, 0, 0)
        return false
    end

    function action.tryStatus(caster, actionTarget, params, container, enabled)
        if enabled == false then
            return false
        end

        if action.amount ~= nil and not state.landed then
            return false
        end

        if forcedMiss and num(caster.actorId, -1) ~= num(actionTarget.actorId, -2) then
            return false
        end

        local statusId = num(params.statusId, 0)
        if statusId == 0 then
            return false
        end

        -- Boundary chances skip the RNG draw: a guaranteed status applies
        -- without consuming stream position, and an impossible one never
        -- rolls. Interior chances draw exactly once.
        if num(command.statusImmune, 0) ~= 0 then
            return false
        end

        local chance = math.max(0, math.min(1,
            num(params.statusChance, 0) + num(command.statusChanceModifier, 0)))
        -- Beneficial status leaves do not resolve a hit, even on a mob recipient.
        local isHostile = state.landed and num(caster.actorId, -1) ~= num(actionTarget.actorId, -2) and
            (isMobActor(caster) or isMobTarget(actionTarget))
        if isHostile and num(params.statusChance, 0) > 0 then
            local attackerLevel = num(command.sourceLevel, 1)
            local defenderLevel = num(command.targetLevel, attackerLevel)
            local delta, resist = 0, 0
            if not isMobActor(caster) then
                local expected = bahamut.stats.expectedForLevel(num(command.sourceClassId, 0), attackerLevel)
                -- A rule that names the action's own accuracy stat replaces the default.
                local stat
                local stage = rules.stages.statusAccuracy
                for index = 1, #stage do
                    stat = stage[index].rule(caster, command, params, expected)
                    if stat ~= nil then
                        break
                    end
                end

                if stat ~= nil then
                    delta = stat
                else
                    -- Enfeebling potency has a level/PIE base; getMod holds its gear and skill.
                    delta = (num(command.sourcePiety, expected.piety) - expected.piety) / 4
                    if caster.getMod ~= nil then
                        delta = delta + num(caster.getMod(bahamut.modifier.ENFEEBLING_MAGIC_POTENCY), 0) +
                            num(caster.getMod(bahamut.modifier.ENFEEBLING_MAGIC_SKILL), 0)
                    end
                end
            end

            if not isMobTarget(actionTarget) then
                local expected = bahamut.stats.expectedForLevel(num(command.targetClassId, 0), defenderLevel)
                resist = num(command.targetMagicEvasion, expected.magic + expected.piety / 4) -
                    (expected.magic + expected.piety / 4)
            end

            local resistanceName = require('data/status_resistance')[statusId]
            local resistanceMod = resistanceName ~= nil and bahamut.modifier[resistanceName] or nil
            if resistanceMod ~= nil then
                if actionTarget.getMod ~= nil then
                    resist = resist + num(actionTarget.getMod(resistanceMod), 0)
                else
                    -- NPC target handles lack getMod; dispatch carries modifiers 73 through 82.
                    local resistances = command.targetAilmentResistance or {}
                    resist = resist + num(resistances[resistanceMod - 72], 0)
                end
            end

            -- Resistance is included above; rules add only an infliction bonus here.
            local bonus = 0
            local bonuses = rules.stages.statusChanceBonus
            for index = 1, #bonuses do
                bonus = bonus + bonuses[index].rule(caster, statusId)
            end

            local base = num(params.statusChance, 0)
            -- Potency/MEVA slope 0.004, uphill penalty 0.03, floor 0.05.
            chance = base * (1 + 0.004 * (delta - resist)) -
                0.03 * math.max(0, defenderLevel - attackerLevel) + bonus
            local pureEnfeeble = state.noDamage and num(command.commandType, 0) == bahamut.commandType.SPELL
            local cap = pureEnfeeble and 0.75 or math.min(1, base + 0.15)
            chance = math.max(0.05, math.min(cap, chance))
        end

        if chance <= 0 then
            return false
        end

        if chance < 1 and math.random() >= chance then
            return false
        end

        -- A marker status confirms this cast without creating a lasting status.
        local markers = rules.stages.statusMarker
        for index = 1, #markers do
            if markers[index].rule(statusId) then
                return true
            end
        end

        local collection = actionTarget.statusEffects
        if collection == nil then
            return false
        end

        collection.addStatusEffect(
            statusId,
            num(params.statusTier, 0),
            num(params.statusMagnitude, 0),
            num(params.statusDuration, 0),
            num(params.statusTick, 0))
        if state.statusRowPending then
            state.statusRowPending = false
            caster:pushActionResult(num(actionTarget.actorId, 0), 0, 0, false,
                bahamut.hitEffect.STATUS_EFFECT_TYPE + statusId, 30328, action.param, 1, 1, 1)
        end

        return true
    end

    return action
end

local function resolveHandle(handles, actorId)
    if handles.source ~= nil and num(handles.source.actorId, -1) == actorId then
        return handles.source
    end

    if handles.target ~= nil and num(handles.target.actorId, -1) == actorId then
        return handles.target
    end

    return nil
end

local function makeContainer(source, target)
    local handles = { source = source, target = target }
    local container = {}

    function container.addHPAbsorbAction(actorId, effectId, amount)
        local dealt = math.floor(num(amount, 0) + 0.5)
        -- The result row applies the heal when the action resolves.
        if source ~= nil and source.pushActionResult ~= nil then
            source:pushActionResult(num(actorId, 0), dealt, false, true)
        end
    end

    function container.addMPAction(actorId, effectId, amount)
        local handle = resolveHandle(handles, num(actorId, 0))
        if handle == nil then
            return
        end

        local gained = math.floor(num(amount, 0) + 0.5)
        if handle.addMP ~= nil then
            handle:addMP(gained)
        elseif handle.setMP ~= nil then
            local updated = num(handle.mp, 0) + gained
            if handle.mpMax ~= nil then
                updated = math.min(num(handle.mpMax, updated), updated)
            end

            handle:setMP(updated)
        end
    end

    function container.addMPAbsorbAction(actorId, effectId, amount)
        container.addMPAction(actorId, effectId, amount)
        -- MP/TP absorb message rows (33007 aspir/siphon) have no packet
        -- contract yet; MP applies silently. No HP row pushed (would corrupt
        -- HP routing).
    end

    function container.addTPAction(actorId, effectId, amount)
        local handle = resolveHandle(handles, num(actorId, 0))
        if handle ~= nil and handle.setTP ~= nil then
            local updated = num(handle.tp, 0) + math.floor(num(amount, 0) + 0.5)
            handle:setTP(math.min(3000, updated))
        end
    end

    function container.addTPAbsorbAction(actorId, effectId, amount)
        container.addTPAction(actorId, effectId, amount)
    end

    return container
end

local function hookNames(commandType)
    if commandType == bahamut.commandType.SPELL then
        return 'onMagicPrepare', 'onMagicStart', 'onSpellCast'
    end

    if commandType == bahamut.commandType.ABILITY then
        return 'onAbilityPrepare', 'onAbilityStart', 'onUseAbility'
    end

    return 'onWeaponSkillPrepare', 'onWeaponSkillStart', 'onUseWeaponSkill'
end

-- Runs a command stage's rules in order: rule(source, command, params, state,
-- container, commandType). The command type is read once for the whole stage,
-- so a rule never sees a type another rule or hook changed. A rule may change
-- params and set state.amountScale.
local function runCommandStage(name, source, command, params, state, container, commandType)
    local stage = rules.stages[name]
    for index = 1, #stage do
        stage[index].rule(source, command, params, state, container, commandType)
    end
end

local function runHooks(commandModule, source, target, command, params, action, container, state, context)
    local commandType = num(command.commandType, 0)
    local prepareName, startName, finishName = hookNames(commandType)
    if commandModule.onMobWeaponSkill ~= nil then
        finishName = 'onMobWeaponSkill'
    end

    local prepare = commandModule[prepareName]
    if prepare ~= nil then
        -- A nonzero Prepare result aborts the command (for example, a
        -- cleanse with nothing to remove or an immunity gate). The chain stops
        -- before Start so no rows ship and the feedback stays visual-only.
        if num(prepare(source, target, params), 0) ~= 0 then
            return false
        end
    end

    local start = commandModule[startName]
    if start ~= nil then
        start(source, target, params)
    end

    params.isCombo = num(command.isCombo, 0) ~= 0
    if params.isCombo then
        local combo = commandModule.onCombo
        if combo ~= nil then
            combo(source, target, params)
        end
    end

    -- Positional: server hitDirection (Front=1,Right=2,Rear=4,Left=8) gated by
    -- params.positionBonus bitmask. Zero bonus means no requirement.
    local bonus = math.floor(num(params.positionBonus, 0))
    local hitDir = math.floor(num(command.hitDirection, 1))
    if bonus ~= 0 and commandModule.onPositional ~= nil then
        local matched = false
        if bit ~= nil and bit.band ~= nil then
            matched = bit.band(bonus, hitDir) ~= 0
        else
            local b, h = bonus, hitDir
            while b > 0 and h > 0 do
                if b % 2 == 1 and h % 2 == 1 then
                    matched = true
                    break
                end

                b = math.floor(b / 2)
                h = math.floor(h / 2)
            end
        end

        if matched then
            commandModule.onPositional(source, target, params)
        end
    end

    runCommandStage('commandStart', source, command, params, state, container, commandType)
    if not isMobActor(source) then
        runCommandStage('playerCommandStart', source, command, params, state, container,
            num(command.commandType, 0))
    end

    local finish = commandModule[finishName]
    if finish ~= nil then
        finish(source, target, params, action, container, context)
    end

    return true
end

-- The common callback bodies. The status always rolls after the action, because
-- tryStatus reads the action's landing.
function bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
end

function bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

function bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

function bahamut.actions.noDamageStatus(caster, target, params, action, actionContainer)
    action.doActionNoDamage(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

-- An Absorb spell marks the target with the received status and gives the
-- caster the granted one; the caller decides whether the spell took hold.
function bahamut.actions.applyAbsorbPair(caster, target, receivedId, grantedId, magnitude, duration)
    target.statusEffects.addStatusEffect(receivedId, 1, magnitude, duration, 0)
    caster.statusEffects.addStatusEffect(grantedId, 1, magnitude, duration, 0)
end

-- The optional context reaches the finish hook as its last argument.
function bahamut.actions.run(commandModule, source, target, command, context)
    -- A rule may run the cast as a view of the source, for example to scale
    -- the ratings it reads.
    local views = rules.stages.sourceView
    for index = 1, #views do
        source = views[index].rule(source, command)
    end

    local params = buildParams(command)
    local state = { landed = false }
    local action = makeAction(source, target, command, params, state)
    local container = makeContainer(source, target)
    local baseRecastMs = num(command.recastTimeMs, 0)
    if runHooks(commandModule, source, target, command, params, action, container, state, context) and
        baseRecastMs ~= 0 and params.recastTimeMs ~= baseRecastMs then
        return math.max(0, math.floor(params.recastTimeMs))
    end
end

function bahamut.actions.runGathering(commandModule, source, target, command)
    local params = buildParams(command)
    local state = { landed = false }
    local action = makeAction(source, source, command, params, state)
    local container = makeContainer(source, source)
    commandModule.onUseAbility(source, source, params, action, container)
end

-- A reload of this file also reloads the modules that registered rules.
rules.reloadOwners('globals/actions')

return bahamut.actions
