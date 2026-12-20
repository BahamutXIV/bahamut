-----------------------------------
-- Magic hit and resist calculations used by battle commands.
-- A spell resists 10 percent at equal levels, 2 points more per
-- level the target stands above the caster. Magic accuracy and magic
-- evasion count at 0.1 point each above their expected values, so an
-- expected caster against an expected target of the same level resists 10
-- percent, 26 at 8 levels above. The hit window clamps to 5-95.
-----------------------------------

bahamut = bahamut or {}
bahamut.combat = bahamut.combat or {}
bahamut.combat.magicHitRate = bahamut.combat.magicHitRate or {}

local baseResistRate = 10.0
local accuracyFactor = 0.1
local levelDeltaBonus = 2.0
local minHitRate = 5.0
local maxHitRate = 95.0
local maxResistRate = 95.0

-- Expected ratings: a player's magic accuracy is 4.8 per level plus a
-- quarter of the expected MND for the class, magic evasion the same with PIE. Mobs
-- follow the normal mob accuracy and evasion curves.
local function expectedMagicAccuracy(level, isPlayer, classId)
    if isPlayer then
        local expected = bahamut.stats.expectedForLevel(classId or 0, level)
        return expected.magic + expected.mind / 4
    end

    return 18 + 4.2 * level
end

local function expectedMagicEvasion(level, isPlayer, classId)
    if isPlayer then
        local expected = bahamut.stats.expectedForLevel(classId or 0, level)
        return expected.magic + expected.piety / 4
    end

    return 14 + 4.0 * level
end

-- options: attackerIsPlayer (default true), defenderIsMob, attackerClassId,
-- defenderClassId, skillModifier and rawResistRate.
function bahamut.combat.magicHitRate.hitRate(magicAccuracy, magicEvasion, attackerLevel, defenderLevel, options)
    options = options or {}
    local attackerIsPlayer = options.attackerIsPlayer ~= false
    local defenderIsPlayer = not options.defenderIsMob
    local attackerLevel = attackerLevel or 1
    local defenderLevel = defenderLevel or attackerLevel
    local accDelta = ((magicAccuracy or 0) - expectedMagicAccuracy(attackerLevel, attackerIsPlayer, options.attackerClassId)) -
        ((magicEvasion or 0) - expectedMagicEvasion(defenderLevel, defenderIsPlayer, options.defenderClassId))
    local levelDelta = attackerLevel - defenderLevel
    local rate = 100.0 - baseResistRate + accDelta * accuracyFactor + levelDelta * levelDeltaBonus
    rate = rate + (options.skillModifier or 0)

    return math.max(minHitRate, math.min(maxHitRate, rate))
end

function bahamut.combat.magicHitRate.resistRate(magicAccuracy, magicEvasion, attackerLevel, defenderLevel, options)
    local hit = bahamut.combat.magicHitRate.hitRate(magicAccuracy, magicEvasion, attackerLevel, defenderLevel, options)
    local resist = 100.0 - hit
    if options ~= nil then
        resist = resist + (options.rawResistRate or 0)
    end

    return math.max(0.0, math.min(maxResistRate, resist))
end

-- Quarter-step partial resists: each successful rate roll halves the rate and
-- steps Single->Double->Triple->Full. Returns tier index 0..4 and multiplier.
function bahamut.combat.magicHitRate.rollResist(resistRate)
    local tier = 0
    local rate = resistRate
    while tier < 4 and math.random() * 100 <= rate do
        rate = rate / 2
        tier = tier + 1
    end

    return tier, 1.0 - 0.25 * tier
end

return bahamut.combat.magicHitRate
