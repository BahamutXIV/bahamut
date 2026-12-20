-----------------------------------
-- Critical Hit Rate and Damage
-- Rate is a percent: the caller lands a crit when
-- math.random() * 100 is strictly below calculate(). Status actions
-- never crit. The caller supplies the physical or the magical rating
-- pair; command type determines which rating pair is supplied. Skill crit
-- bonuses stay at their script defaults until a command carries them.
-- A notorious monster never crits a lower-level player. Retail Ifrit
-- landed no crit in 70 swings while normal monsters did.
-----------------------------------

bahamut = bahamut or {}
bahamut.combat = bahamut.combat or {}
bahamut.combat.criticalHitRate = bahamut.combat.criticalHitRate or {}

-- 7.5 percent at even level, -0.3 per level the defender
-- stands above and +0.74 per level below, +0.16 per rating point,
-- clamped to 1-30 percent.
local baseCritRate = 7.5
local abovePerLevel = 0.3
local belowPerLevel = 0.74
local ratingFactor = 0.16
local minCritRate = 1.0
local maxCritRate = 30.0

-- Crits deal 1.21x at even level, 0.015 less per level the
-- defender stands above and 0.03 more per level below, 0.002 per crit power
-- point over resilience, clamped to 1.15-1.75.
local baseCritBonus = 1.21
local abovePerLevelBonus = 0.015
local belowPerLevelBonus = 0.03
local powerFactor = 0.002
local minCritDamage = 1.15
local maxCritDamage = 1.75

function bahamut.combat.criticalHitRate.calculate(attackerRating, defenderEvasion, options)
    if options ~= nil and options.isStatusAction then
        return 0.0
    end

    if options ~= nil and options.attackerIsNotorious and options.defenderIsPlayer and
        options.attackerLevel ~= nil and options.defenderLevel ~= nil and
        options.defenderLevel < options.attackerLevel then
        return 0.0
    end

    local rate = baseCritRate + (attackerRating - defenderEvasion) * ratingFactor
    if options ~= nil and options.attackerLevel ~= nil then
        local dlvl = (options.defenderLevel or options.attackerLevel) - options.attackerLevel
        if dlvl >= 0 then
            rate = rate - abovePerLevel * dlvl
        else
            rate = rate - belowPerLevel * dlvl
        end
    end

    if options ~= nil then
        rate = rate + (options.skillBonusCritRate or 0) * ratingFactor
        rate = rate + (options.rawCritRate or 0)
    end

    return math.max(minCritRate, math.min(maxCritRate, rate))
end

function bahamut.combat.criticalHitRate.damageMultiplier(attackerLevel, defenderLevel, options)
    local levelDelta = defenderLevel - attackerLevel
    local bonus
    if levelDelta >= 0 then
        bonus = baseCritBonus - abovePerLevelBonus * levelDelta
    else
        bonus = baseCritBonus - belowPerLevelBonus * levelDelta
    end

    if options ~= nil then
        local power = options.attackerCritPower or 0
        local resilience = options.defenderCritResilience or 0
        bonus = bonus + (power - resilience) * powerFactor
    end

    bonus = math.max(minCritDamage, math.min(maxCritDamage, bonus))
    if options ~= nil and options.skillCritDamageModifier ~= nil then
        bonus = bonus * options.skillCritDamageModifier
    end

    if options ~= nil and options.skillCritDamageBonus ~= nil then
        bonus = bonus + options.skillCritDamageBonus
    end

    return bonus
end

return bahamut.combat.criticalHitRate
