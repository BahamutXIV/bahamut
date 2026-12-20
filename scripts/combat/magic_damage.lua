-----------------------------------
-- Magic damage calculations used by battle commands.
-- A spell deals its client magnitude per 1000 times a
-- level spell unit, a caster stat ratio, a target level factor and the
-- target's percentage resistance, with 0.95-1.05 variance. The stat ratio measures
-- the caster's attack magic against the naked-character line of its own
-- class from bahamut.stats.expectedForLevel, blended with the spell's weighted
-- stats; mobs sit at ratio 1.
-----------------------------------

bahamut = bahamut or {}
bahamut.combat = bahamut.combat or {}
bahamut.combat.magicDamage = bahamut.combat.magicDamage or {}

require('combat/weapon_damage')

local elementAttackFactor = 1.0
-- One magnitude-1000 spell at stat ratio 1 deals 2.8 times an
-- expected weapon damage.
local spellUnitPerWeaponDamage = 2.8
-- The level base and a caster with no class id use the
-- Thaumaturge's line, the class the spell bands were fitted against.
local defaultCasterClass = 22
local intPerAttackMagic = 4
local statRatioMin = 0.25
local statRatioMax = 2.5
-- Targets below the caster take more. The -15 and -49
-- points come from measured Lv50 Fire hits, the rest is interpolated.
local levelBelow = { { 0, 1.0 }, { 5, 1.25 }, { 10, 2.2 }, { 15, 4.1 }, { 49, 6.7 } }
local abovePerLevel = 0.025
local aboveFloor = 0.3

local function softCapped(value)
    return math.floor(value)
end

-- Attack magic is the level base plus a quarter of INT plus gear attack
-- magic potency and elemental skill. The potency modifier holds gear only,
-- so the level base comes from the expected line.
function bahamut.combat.magicDamage.attackPower(intelligence, attackMagicPotency, elementPotency, level, baseMultiplier)
    local expected = bahamut.stats.expectedForLevel(defaultCasterClass, level or 1)
    local intel = math.max(0, softCapped(intelligence or 0)) / intPerAttackMagic
    -- Native projection already penalizes gear potency; scale the base added here once.
    return math.max(1, (expected.magic + intel) * (baseMultiplier or 1) + (attackMagicPotency or 0) +
        (elementPotency or 0) * elementAttackFactor)
end

function bahamut.combat.magicDamage.spellUnit(level)
    return spellUnitPerWeaponDamage * bahamut.combat.expectedWeaponDamage(level)
end

-- A spell's client stat pairs (statWeights, keyed by stat
-- name) weight the caster's stats against its class line, and that stat
-- term blends half and half with the attack magic term. statsOnly uses the
-- stat term alone. A missing caster stat reads as expected.
function bahamut.combat.magicDamage.statRatio(attackPower, level, isMob, casterClassId, options)
    if isMob then
        return 1
    end

    local expectedLine = bahamut.stats.expectedForLevel(casterClassId or defaultCasterClass, math.max(level or 1, 1))
    local expectedAttack = math.max(1, expectedLine.magic + expectedLine.intelligence / intPerAttackMagic)
    local ratio = (attackPower or 1) / expectedAttack
    options = options or {}
    if options.statWeights ~= nil then
        local attributes = options.attributes or {}
        local weighted, expected = 0, 0
        for name, weight in pairs(options.statWeights) do
            weighted = weighted + weight * (attributes[name] or expectedLine[name] or 0)
            expected = expected + weight * (expectedLine[name] or 0)
        end

        if expected > 0 then
            if options.statsOnly then
                ratio = weighted / expected
            else
                ratio = 0.5 * ratio + 0.5 * weighted / expected
            end
        end
    end

    return math.max(statRatioMin, math.min(statRatioMax, ratio))
end

function bahamut.combat.magicDamage.levelMultiplier(attackerLevel, defenderLevel)
    local dlvl = (defenderLevel or 1) - (attackerLevel or 1)
    if dlvl >= 0 then
        return math.max(aboveFloor, 1 - abovePerLevel * dlvl)
    end

    local below = -dlvl
    for index = 2, #levelBelow do
        local low, high = levelBelow[index - 1], levelBelow[index]
        if below <= high[1] then
            return low[2] + (high[2] - low[2]) * (below - low[1]) / (high[1] - low[1])
        end
    end

    return levelBelow[#levelBelow][2]
end

function bahamut.combat.magicDamage.defensePower(elementDefense, magicResistance)
    return magicResistance or 0
end

function bahamut.combat.magicDamage.calculate(
    magnitude,
    attackPower,
    defensePower,
    attackerLevel,
    defenderLevel,
    isMob,
    casterClassId,
    ratioOptions)
    local base = math.max(0, magnitude or 0) / 1000 * bahamut.combat.magicDamage.spellUnit(attackerLevel)
    base = base * bahamut.combat.magicDamage.statRatio(attackPower, attackerLevel, isMob, casterClassId, ratioOptions)
    base = base * bahamut.combat.magicDamage.levelMultiplier(attackerLevel, defenderLevel)
    -- Magic Resistance is a percentage reduction.
    base = base * math.max(0, 1 - (defensePower or 0) / 100)
    local variance = 0.95 + math.random() * 0.10
    local dealt = math.floor(base * variance + 0.5)
    if dealt < 1 then
        dealt = 1
    end

    return dealt
end

-- Heal criticals use the even-level magic curves, without target defenses.
function bahamut.combat.magicDamage.healCrit(caster, roll, bonusRating)
    local rate = math.max(1, math.min(30, 7.5 +
        0.16 * (caster.getMod(bahamut.modifier.MAGIC_CRITICAL_HIT_RATING) + (bonusRating or 0)) +
        caster.getMod(bahamut.modifier.RAW_CRIT_RATE)))
    if (roll or math.random()) * 100 >= rate then
        return 1
    end

    return math.max(1.15, math.min(1.75, 1.21 +
        0.002 * caster.getMod(bahamut.modifier.MAGIC_CRITICAL_HIT_POTENCY)))
end

function bahamut.combat.magicDamage.healVariance(roll)
    return 0.97 + (roll or math.random()) * 0.06
end

-- Cure-family heal before variance and rounding, scaled by magnitude per 1000.
-- Curaga applies variance to the pool before distributing the shares.
local conjurerHpPerPotency = 1.15
local otherHpPerPotency = 1.10
local conjurerHpPerMind = 0.25
local hpPerVitality = 0.1

-- Battle npcs carry no gear and no level base in HEALING_MAGIC_POTENCY, so
-- an ally Cure read off its own mods heals about 1 HP. A mob caster heals as
-- a geared Conjurer of its level instead [DESIGN]: potency is the naked line
-- 4.8 x level + MND/4 (the line fitted to the retail Lv27 cross-class Cure,
-- 151-166), times a gear ratio. A geared Lv50 White Mage's 484 potency is 1.6
-- times the naked 302; 1.55 leaves room for the expected VIT term and centres
-- Lv50 at ~620 in the observed 601-635. Lv1 lands ~27, a fifth of a Lv1
-- player's ~122 HP (Lv15 ~175, Lv30 ~350, between a fifth and half of player HP
-- throughout). Authored pool potency adds on top; authored MND/VIT count when
-- above the expected line. The healer line applies whatever the pool's job.
local mobHealPotencyPerLevel = 4.8
local mobHealGearRatio = 1.55
local conjurerClass = 23
local npcActorIdFloor = 0x40000000

local function isMobCaster(caster)
    if caster.isPlayer ~= nil then
        return caster.isPlayer == false
    end

    return (tonumber(caster.actorId) or 0) >= npcActorIdFloor
end

local function casterLevel(caster)
    local level = caster.getLevel ~= nil and caster.getLevel() or caster.level
    return math.max(1, tonumber(level) or 1)
end

local function mobHealBase(caster)
    local expected = bahamut.stats.expectedForLevel(conjurerClass, casterLevel(caster))
    local mind = math.max(caster.getMod(bahamut.modifier.MIND), expected.mind)
    local vitality = math.max(caster.getMod(bahamut.modifier.VITALITY), expected.vitality)
    local potency = mobHealGearRatio * (mobHealPotencyPerLevel * casterLevel(caster) + mind / 4) +
        caster.getMod(bahamut.modifier.HEALING_MAGIC_POTENCY)
    return conjurerHpPerPotency * potency + conjurerHpPerMind * mind + hpPerVitality * vitality
end

-- A mob caster has no enhancement magic potency of its own, so it casts as a
-- naked Conjurer of its level: the player line 4.8 x level + VIT/4 [DESIGN].
function bahamut.combat.magicDamage.mobEnhancementPotency(caster)
    local expected = bahamut.stats.expectedForLevel(conjurerClass, casterLevel(caster))
    local vitality = math.max(caster.getMod(bahamut.modifier.VITALITY), expected.vitality)
    return mobHealPotencyPerLevel * casterLevel(caster) + vitality / 4
end

function bahamut.combat.magicDamage.healAmount(caster, target, magnitude)
    local amount
    if isMobCaster(caster) then
        amount = mobHealBase(caster)
    else
        local hpPerPotency = otherHpPerPotency
        local hpPerMind = 0
        if caster.getClass ~= nil and caster.getClass() == conjurerClass then
            hpPerPotency = conjurerHpPerPotency
            hpPerMind = conjurerHpPerMind
        end

        amount = hpPerPotency * caster.getMod(bahamut.modifier.HEALING_MAGIC_POTENCY) +
            hpPerMind * caster.getMod(bahamut.modifier.MIND) +
            hpPerVitality * caster.getMod(bahamut.modifier.VITALITY)
    end

    amount = amount * (1 + caster.getMod(bahamut.modifier.CURE_POTENCY) / 100)
    if type(target) == 'table' and type(target.getMod) == 'function' then
        amount = amount * (1 + target.getMod(bahamut.modifier.HEALING_RECEIVED) / 100)
    end

    return amount * math.max(0, magnitude or 0) / 1000
end

-- A party heal spends one pool on all the members it reaches, lowest
-- HP fraction first. A member takes at most half of the pool and at most the
-- HP it is missing, and the members are raised toward one common HP fraction
-- (the level); the level is 1 when the pool covers everyone, else the highest
-- one the pool can pay for.
function bahamut.combat.magicDamage.partyHealShare(pool, level, hp, maxHp)
    if maxHp <= 0 then
        return 0
    end

    return math.max(0, math.min(pool / 2, maxHp - hp, maxHp * level - hp))
end

-- The members' HP are parallel lists in dispatch order.
function bahamut.combat.magicDamage.partyHealLevel(pool, hps, maxHps)
    local share = bahamut.combat.magicDamage.partyHealShare
    local function total(level)
        local sum = 0
        for index, hp in ipairs(hps) do
            sum = sum + share(pool, level, hp, maxHps[index] or 0)
        end

        return sum
    end

    if total(1) <= pool then
        return 1
    end

    local low, high = 0, 1
    for _ = 1, 30 do
        local mid = (low + high) / 2
        if total(mid) > pool then
            high = mid
        else
            low = mid
        end
    end

    return low
end

return bahamut.combat.magicDamage
