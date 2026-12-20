-----------------------------------
-- Physical Hit Rate
-- A player swing starts at 95 percent and a mob swing at 87.
-- Each level the defender stands above the attacker removes 1.5 points,
-- and 4.5 past the fourth; each level below adds one. Accuracy and
-- evasion count at 0.25 points each above their expected values.
-- Player accuracy and evasion use the attack-base curve, so only gear and
-- buffs move the rating term. A player attacker adds
-- 0.14 per DEX point above the expected DEX for the class, and DEX counts there only.
-- The result is clamped to 5-99.9 percent.
-----------------------------------

bahamut = bahamut or {}
bahamut.combat = bahamut.combat or {}
bahamut.combat.physicalHitRate = bahamut.combat.physicalHitRate or {}

require('combat/mob_stats')

local playerBase = 95
local mobBase = 87
local abovePerLevel = 1.5
local gapKnee = 4
local gapPerLevel = 4.5
local belowPerLevel = 1.0
local ratingFactor = 0.25
local dexterityFactor = 0.14
local minRate = 5
local maxRate = 99.9

-- Player ratings use the level base before gear.
local function playerRatingBase(level)
    local expected = bahamut.stats.expectedForLevel(0, level)
    return expected.attack - expected.strength * 2 / 3
end

-- Mobs follow the normal mob accuracy and evasion curves, scaled by the
-- low-level multiplier the mob stats carry, so an expected mob below Lv12 is
-- measured against itself.
local function expectedAccuracy(level, isPlayer)
    if isPlayer then
        return playerRatingBase(level)
    end

    return bahamut.combat.mobStats.scale(18 + 4.2 * level, level)
end

local function expectedEvasion(level, isPlayer)
    if isPlayer then
        return playerRatingBase(level)
    end

    return bahamut.combat.mobStats.scale(14 + 4.0 * level, level)
end

function bahamut.combat.physicalHitRate.levelTerm(attackerLevel, defenderLevel)
    local dlvl = (defenderLevel or 1) - (attackerLevel or 1)
    if dlvl <= 0 then
        return -dlvl * belowPerLevel
    end

    local term = -abovePerLevel * math.min(dlvl, gapKnee)
    if dlvl > gapKnee then
        term = term - gapPerLevel * (dlvl - gapKnee)
    end

    return term
end

function bahamut.combat.physicalHitRate.calculate(accuracy, evasion, options)
    options = options or {}
    local attackerIsPlayer = options.attackerIsPlayer ~= false
    local defenderIsPlayer = not options.defenderIsMob
    local attackerLevel = options.attackerLevel or 1
    local defenderLevel = options.defenderLevel or attackerLevel

    local effectiveAccuracy = (accuracy or 0)
    if options.isRanged then
        effectiveAccuracy = effectiveAccuracy + (options.rangedAccuracy or 0)
    end

    local rate = attackerIsPlayer and playerBase or mobBase
    rate = rate + bahamut.combat.physicalHitRate.levelTerm(attackerLevel, defenderLevel)
    -- Mobs carry no DEX term. A missing DEX reads as expected.
    local dexterity = 0
    local expectedDexterity = 0
    if attackerIsPlayer then
        expectedDexterity = bahamut.stats.expectedForLevel(options.attackerClassId or 0, attackerLevel).dexterity
        dexterity = options.attackerDexterity or expectedDexterity
    end

    rate = rate + ratingFactor * (effectiveAccuracy - expectedAccuracy(attackerLevel, attackerIsPlayer))
    rate = rate + dexterityFactor * (dexterity - expectedDexterity)
    rate = rate - ratingFactor * ((evasion or 0) - expectedEvasion(defenderLevel, defenderIsPlayer))
    rate = rate + (options.hitBuff or 0) + (options.skillModifier or 0) - (options.evadeBuff or 0)

    return math.max(minRate, math.min(maxRate, rate)) / 100
end

return bahamut.combat.physicalHitRate
