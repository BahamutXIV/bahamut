-----------------------------------
-- Physical damage calculations used by battle commands.
-- Weapon-driven raw damage and the mob defender cut are fitted
-- to xivl-captures:studies/battle-result-actor-join/derived/anchor-summary.csv
-- rows A09-A19.
-- The stat ratio weights and the weapon DPS caps fit
-- level 50 readings. These weights and caps, the auto-attack cap and the
-- player defender cut measure a character against the
-- expected one for the class from bahamut.stats.expectedForLevel, so one coefficient serves
-- level 1 and level 50.
-- Physical damage varies uniformly by 8 percent either way.
-----------------------------------

bahamut = bahamut or {}
bahamut.combat = bahamut.combat or {}
bahamut.combat.physicalDamage = bahamut.combat.physicalDamage or {}

require('combat/weapon_damage')
require('combat/mob_stats')

local defenseVitalityWeight = 0.67
local autoAttackCoefficient = 1.6
local autoAttackDelayExponent = 0.55
local weaponskillCoefficient = 12
local weaponskillDelayExponent = 0.72
local referenceDelaySeconds = 3
local statRatioMin = 0.25
local statRatioMax = 2.5
local primaryStatWeight = 0.8
local secondaryStatWeight = 0.68
local attackWeight = 0.38
local attackPerStrength = 2 / 3
local capReferenceDps = 34.62
local weaponskillPrimaryCap = 318
local weaponskillPrimaryCapPerDps = 6
local weaponskillSecondaryCap = 280
local weaponskillSecondaryCapPerDps = 5
local autoAttackStatCap = 280
local playerDefenseShare = 3
local levelPenaltyPerLevel = 0.07
local levelPenaltyFloor = 0.3
local levelBonusPerLevel = 0.05
local levelBonusCap = 1.5
local mobDefenseShare = 3
local mobLevelGapKnee = 4
local mobLevelGapPerLevel = 0.14
local mobLevelGapFloorShare = 0.2
local physicalVariance = 0.08

-- Maps a uniform roll in [0, 1) to the 0.92-1.08 damage multiplier.
function bahamut.combat.physicalDamage.variance(roll)
    return 1 - physicalVariance + roll * 2 * physicalVariance
end

-- The stat pair a class swings with, by class id, with jobs read through
-- their base class: 2 PUG, 3 GLA, 4 MRD, 7 ARC, 8 LNC, 22 THM, 23 CNJ.
local physicalStatPairs =
{
    [2] = { 'strength', 'intelligence' },
    [3] = { 'strength', 'mind' },
    [4] = { 'strength', 'vitality' },
    [7] = { 'piety', 'dexterity' },
    [8] = { 'strength', 'piety' },
    [22] = { 'mind', 'piety' },
    [23] = { 'mind', 'piety' },
}
local defaultStatPair = { 'strength', 'vitality' }
local jobBaseClass = { [15] = 2, [16] = 3, [17] = 4, [18] = 7, [19] = 8, [26] = 22, [27] = 23 }

local function expectedLine(classId, level)
    return bahamut.stats.expectedForLevel(classId or 0, math.max(level or 1, 1))
end

-- The weapon sets the attribute caps, not the level or the target. A missing
-- weapon DPS leaves both uncapped. Auto-attacks use the weaponskill caps
-- held to 280.
function bahamut.combat.physicalDamage.statCaps(weaponDps, isWeaponskill)
    if weaponDps == nil then
        return math.huge, math.huge
    end

    local excess = weaponDps - capReferenceDps
    local primary = weaponskillPrimaryCap + weaponskillPrimaryCapPerDps * excess
    local secondary = weaponskillSecondaryCap + weaponskillSecondaryCapPerDps * excess
    if not isWeaponskill then
        primary = math.min(autoAttackStatCap, primary)
        secondary = math.min(autoAttackStatCap, secondary)
    end

    return math.max(primary, 1), math.max(secondary, 1)
end

-- A character against an expected one for the class of the same level: the class stat
-- pair held to the weapon caps and Attack, which counts the level base, the
-- caller's displayed and status Attack, and two thirds of STR. Options:
-- classId, attributes (strength, vitality, dexterity, intelligence, mind,
-- piety; a missing one reads as expected), weaponDps and weaponskill.
function bahamut.combat.physicalDamage.statRatio(strength, attack, attackModifier, level, options)
    options = options or {}
    local classId = options.classId or 0
    local pair = physicalStatPairs[jobBaseClass[classId] or classId] or defaultStatPair
    local expected = expectedLine(classId, level)
    local attributes = options.attributes or {}
    local function actual(name)
        if name == 'strength' then
            return strength or expected.strength
        end

        return attributes[name] or expected[name]
    end

    local primaryCap, secondaryCap = bahamut.combat.physicalDamage.statCaps(
        options.weaponDps, options.weaponskill)
    local primary = math.min(actual(pair[1]), primaryCap)
    local secondary = math.min(actual(pair[2]), secondaryCap)
    local primaryExpected = math.min(expected[pair[1]], primaryCap)
    local secondaryExpected = math.min(expected[pair[2]], secondaryCap)
    local levelAttack = expected.attack - expected.strength * attackPerStrength
    local totalAttack = (attack or levelAttack) + (attackModifier or 0) +
        actual('strength') * attackPerStrength

    local ratio = (primaryStatWeight * primary + secondaryStatWeight * secondary + attackWeight * totalAttack) /
        (primaryStatWeight * primaryExpected + secondaryStatWeight * secondaryExpected +
            attackWeight * expected.attack)
    return math.max(statRatioMin, math.min(statRatioMax, ratio))
end

function bahamut.combat.physicalDamage.levelFactor(attackerLevel, defenderLevel)
    local dlvl = (defenderLevel or 1) - (attackerLevel or 1)
    if dlvl > 0 then
        return math.max(levelPenaltyFloor, 1 - levelPenaltyPerLevel * dlvl)
    end

    return math.min(levelBonusCap, 1 - levelBonusPerLevel * dlvl)
end

function bahamut.combat.physicalDamage.autoAttackRaw(weaponDamage, delaySeconds, statRatio, levelFactor)
    return autoAttackCoefficient * weaponDamage *
        (delaySeconds / referenceDelaySeconds) ^ autoAttackDelayExponent *
        statRatio * levelFactor
end

-- Potency is the weaponskill base_potency, 100 for the reference ratio.
function bahamut.combat.physicalDamage.weaponskillRaw(weaponDamage, delaySeconds, potency, statRatio, levelFactor)
    return weaponskillCoefficient * (weaponDamage / delaySeconds) *
        (delaySeconds / referenceDelaySeconds) ^ weaponskillDelayExponent *
        (potency / 100) * statRatio * levelFactor
end

-- Mob weapon damage is 7 + level, scaled by the pool combat_dmg_mult.
function bahamut.combat.physicalDamage.mobAutoAttackRaw(level, damageMultiplier, delaySeconds, levelFactor)
    return autoAttackCoefficient * (7 + math.max(level or 1, 1)) * (damageMultiplier or 1) *
        (delaySeconds / referenceDelaySeconds) ^ autoAttackDelayExponent * levelFactor
end

-- The DEF + 0.67 VIT of an expected mob with the stats the mob builder gives it,
-- so an expected Lv1-11 mob is measured against itself.
function bahamut.combat.physicalDamage.expectedMobDefense(level)
    local lvl = math.max(level or 1, 1)
    local mobStats = bahamut.combat.mobStats
    return mobStats.scale(16 + 4 * lvl, lvl) + defenseVitalityWeight * mobStats.scale(12 + 3.2 * lvl, lvl)
end

-- Mob defenders cut damage by DEF + 0.67 VIT against an expected mob of their
-- level, then subtract a gap term past a 4-level defender advantage.
function bahamut.combat.physicalDamage.mobDefenderCut(raw, defense, vitality, attackerLevel, defenderLevel)
    local effective = (defense or 0) + defenseVitalityWeight * (vitality or 0)
    local expectedDefense = bahamut.combat.physicalDamage.expectedMobDefense(defenderLevel)
    local dealt = raw * mobDefenseShare * expectedDefense / (effective + mobDefenseShare * expectedDefense)
    local over = (defenderLevel or 1) - (attackerLevel or 1) - mobLevelGapKnee
    if over > 0 then
        local gap = mobLevelGapPerLevel * over *
            bahamut.combat.expectedWeaponDamage(defenderLevel) * effective / expectedDefense
        dealt = math.max(dealt - gap, mobLevelGapFloorShare * dealt)
    end

    return dealt
end

-- Player defenders cut damage by DEF + 0.67 VIT against the expected DEF of a
-- geared player of their level, so an expected Lv1 and Lv50 player both take
-- 25 percent less.
function bahamut.combat.physicalDamage.playerDefenderCut(raw, defense, vitality, defenderLevel, defenderClassId)
    local effective = math.max(0, defense or 0) + defenseVitalityWeight * (vitality or 0)
    local expected = expectedLine(defenderClassId, defenderLevel).defense
    return raw * playerDefenseShare * expected / (effective + playerDefenseShare * expected)
end

-- Shared defender step for autos and weaponskills. The class id of a player
-- defender is optional and reads as the default profile.
function bahamut.combat.physicalDamage.defend(
    raw,
    defense,
    vitality,
    attackerLevel,
    defenderLevel,
    defenderIsMob,
    defenderClassId)
    if defenderIsMob then
        return bahamut.combat.physicalDamage.mobDefenderCut(
            raw, defense, vitality, attackerLevel, defenderLevel)
    end

    return bahamut.combat.physicalDamage.playerDefenderCut(
        raw, defense, vitality, defenderLevel, defenderClassId)
end

return bahamut.combat.physicalDamage
