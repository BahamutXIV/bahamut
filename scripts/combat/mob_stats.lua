-----------------------------------
-- Mob Stats
-- The low-level stat multiplier mobs carry, shared by the physical damage and
-- hit rate formulas.
-----------------------------------

bahamut = bahamut or {}
bahamut.combat = bahamut.combat or {}
bahamut.combat.mobStats = bahamut.combat.mobStats or {}

local mobStats = bahamut.combat.mobStats

local levelOneMultiplier = 0.65
local lowLevelPlateauEnd = 5
local fullStrengthLevel = 12

-- Mirrors LevelScaledStatMultiplier in src/map/utils/mobutils.cpp: mobs below
-- Lv12 carry 0.65 of their level stats up to Lv5, then ease back to full
-- strength at Lv12.
function mobStats.levelMultiplier(level)
    local lvl = math.max(level or 1, 1)
    if lvl <= lowLevelPlateauEnd then
        return levelOneMultiplier
    end

    if lvl >= fullStrengthLevel then
        return 1
    end

    local t = (lvl - lowLevelPlateauEnd) / (fullStrengthLevel - lowLevelPlateauEnd)
    return levelOneMultiplier + (1 - levelOneMultiplier) * t ^ 1.35
end

-- A mob stat after the low-level multiplier. The mob builder truncates it, so
-- the truncation applies where the multiplier does; levels from 12 keep the
-- continuous line.
function mobStats.scale(value, level)
    local multiplier = mobStats.levelMultiplier(level)
    if multiplier >= 1 then
        return value
    end

    return math.floor(value * multiplier)
end
