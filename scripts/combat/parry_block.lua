-----------------------------------
-- Parry and Block
-- Players block or parry mob auto-attacks, fitted to
-- xivl-captures:studies/battle-result-actor-join/derived/anchor-summary.csv
-- rows A04-A08. A defender with CAN_BLOCK blocks from 20 percent, any other
-- player parries from 13; each level the attacker leads removes 1.0 or 0.5
-- points. BLOCK_RATE and PARRY add 0.2 and 0.1 per point and the raw rates
-- add directly. Rear hits are never defended and a defended hit cannot
-- crit. A parried hit keeps half its damage. A block removes 45 percent,
-- 2 points less per level the attacker leads, plus 0.2 per BLOCK point,
-- held within 20-75 percent.
-- DEX and VIT count against the expected value for the class, so an expected
-- Lv1 and Lv50 player defend alike. Each DEX point above expected adds 0.07
-- to a parry or 0.1 to a block, and each VIT point above expected adds 0.1
-- to the block cut.
-----------------------------------

bahamut = bahamut or {}
bahamut.combat = bahamut.combat or {}
bahamut.combat.parryBlock = bahamut.combat.parryBlock or {}

-- Result codes pushed as the third pushActionResult argument.
bahamut.combat.parryBlock.NONE = 0
bahamut.combat.parryBlock.BLOCK = 2
bahamut.combat.parryBlock.PARRY = 3

local rearHitDirection = 4
local blockBase = 20
local blockPerLevel = 1.0
local blockRatingFactor = 0.2
local blockDexterityFactor = 0.1
local blockCap = 75
local parryBase = 13
local parryPerLevel = 0.5
local parryRatingFactor = 0.1
local parryDexterityFactor = 0.07
local parryCap = 30
local parryShare = 50
local blockCutBase = 45
local blockCutPerLevel = 2
local blockCutFactor = 0.2
local blockCutVitalityFactor = 0.1
local blockCutMin = 20
local blockCutMax = 75

local function num(value)
    return tonumber(value) or 0
end

-- Points of DEX the defender holds over an expected player of their class and
-- level. A command without the defender's DEX reads as expected.
function bahamut.combat.parryBlock.dexterityOffset(command, defenderLevel)
    if command.targetDexterity == nil then
        return 0
    end

    local expected = bahamut.stats.expectedForLevel(num(command.targetClassId), defenderLevel or 1)
    return num(command.targetDexterity) - expected.dexterity
end

-- Points of VIT the defender holds over an expected player of their class and
-- level. A command without the defender's VIT reads as expected.
function bahamut.combat.parryBlock.vitalityOffset(command, defenderLevel)
    if command.targetVitality == nil then
        return 0
    end

    local expected = bahamut.stats.expectedForLevel(num(command.targetClassId), defenderLevel or 1)
    return num(command.targetVitality) - expected.vitality
end

function bahamut.combat.parryBlock.blockRate(levelLead, blockRate, rawBlockRate, dexterityOffset)
    local rate = blockBase - blockPerLevel * (levelLead or 0) +
        blockRatingFactor * (blockRate or 0) + (rawBlockRate or 0) +
        blockDexterityFactor * (dexterityOffset or 0)
    return math.max(0, math.min(blockCap, rate))
end

function bahamut.combat.parryBlock.parryRate(levelLead, parry, rawParryRate, dexterityOffset)
    local rate = parryBase - parryPerLevel * (levelLead or 0) +
        parryRatingFactor * (parry or 0) + (rawParryRate or 0) +
        parryDexterityFactor * (dexterityOffset or 0)
    return math.max(0, math.min(parryCap, rate))
end

-- Returns the outcome a defender attempts and its percent rate.
function bahamut.combat.parryBlock.rate(command, attackerLevel, defenderLevel)
    local lead = (attackerLevel or 1) - (defenderLevel or 1)
    local dexterityOffset = bahamut.combat.parryBlock.dexterityOffset(command, defenderLevel)
    if num(command.targetCanBlock) ~= 0 then
        return bahamut.combat.parryBlock.BLOCK, bahamut.combat.parryBlock.blockRate(
            lead, num(command.targetBlockRate), num(command.targetRawBlockRate), dexterityOffset)
    end

    return bahamut.combat.parryBlock.PARRY, bahamut.combat.parryBlock.parryRate(
        lead, num(command.targetParry), num(command.targetRawParryRate), dexterityOffset)
end

-- Draws once unless the hit lands from the rear.
function bahamut.combat.parryBlock.roll(command, attackerLevel, defenderLevel)
    if num(command.hitDirection) == rearHitDirection then
        return bahamut.combat.parryBlock.NONE
    end

    if num(command.targetAegisBoon) ~= 0 and num(command.targetCanBlock) ~= 0 then
        return bahamut.combat.parryBlock.BLOCK
    end

    local outcome, rate = bahamut.combat.parryBlock.rate(command, attackerLevel, defenderLevel)
    if math.random() * 100 < rate then
        return outcome
    end

    return bahamut.combat.parryBlock.NONE
end

-- Percent of a blocked hit the shield removes.
function bahamut.combat.parryBlock.blockCut(levelLead, block, vitalityOffset)
    local cut = blockCutBase - blockCutPerLevel * (levelLead or 0) + blockCutFactor * (block or 0) +
        blockCutVitalityFactor * (vitalityOffset or 0)
    return math.max(blockCutMin, math.min(blockCutMax, cut))
end

function bahamut.combat.parryBlock.defendedDamage(amount, outcome, levelLead, block, vitalityOffset)
    if outcome == bahamut.combat.parryBlock.PARRY then
        return amount * parryShare / 100
    end

    if outcome == bahamut.combat.parryBlock.BLOCK then
        return amount * (100 - bahamut.combat.parryBlock.blockCut(levelLead, block, vitalityOffset)) / 100
    end

    return amount
end

return bahamut.combat.parryBlock
