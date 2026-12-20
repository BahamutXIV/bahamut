-----------------------------------
-- Expected Stats Stub
-- Specs that load combat modules without the native host have no
-- bahamut.stats.expectedForLevel. This mirrors CalculateExpectedStats in
-- src/map/utils/charutils.cpp; the specs and the native tests pin the same
-- values, so a drift in either shows up there.
-----------------------------------

if bahamut and bahamut.test and bahamut.test.expectedStats then
    return bahamut.test.expectedStats
end

bahamut = bahamut or {}
bahamut.test = bahamut.test or {}
dofile('scripts/enum/class_name.lua')

local attributeCurve = { { 1, 21 }, { 8, 34 }, { 9, 36 }, { 20, 62 }, { 30, 98 }, { 40, 148 }, { 50, 205 } }
local attackBaseCurve = { { 1, 53 }, { 8, 74 }, { 9, 77 }, { 20, 115 }, { 30, 170 }, { 40, 250 }, { 50, 340 } }
local gearDefenseCurve = { { 1, 30 }, { 50, 1000 } }

-- Multipliers by attribute, then the attributes that take the automatic
-- bonus allocation. Jobs read their base class.
local profiles =
{
    [bahamut.classId.PUG] =
    {
        strength = 1.08,
        vitality = 0.98,
        dexterity = 1.00,
        intelligence = 1.06,
        mind = 0.92,
        piety = 0.92,
        primary = 'strength',
        secondary = 'intelligence',
    },
    [bahamut.classId.GLA] =
    {
        strength = 1.06,
        vitality = 1.04,
        dexterity = 1.00,
        intelligence = 0.90,
        mind = 1.06,
        piety = 0.92,
        primary = 'strength',
        secondary = 'mind',
    },
    [bahamut.classId.MRD] =
    {
        strength = 1.08,
        vitality = 1.08,
        dexterity = 0.98,
        intelligence = 0.90,
        mind = 0.90,
        piety = 0.90,
        primary = 'strength',
        secondary = 'vitality',
    },
    [bahamut.classId.ARC] =
    {
        strength = 1.00,
        vitality = 0.95,
        dexterity = 1.08,
        intelligence = 0.92,
        mind = 0.95,
        piety = 1.08,
        primary = 'piety',
        secondary = 'dexterity',
    },
    [bahamut.classId.LNC] =
    {
        strength = 1.08,
        vitality = 0.98,
        dexterity = 1.02,
        intelligence = 0.90,
        mind = 0.92,
        piety = 1.06,
        primary = 'strength',
        secondary = 'piety',
    },
    [bahamut.classId.THM] =
    {
        strength = 0.90,
        vitality = 0.92,
        dexterity = 0.95,
        intelligence = 1.10,
        mind = 1.00,
        piety = 1.06,
        primary = 'intelligence',
        secondary = 'piety',
    },
    [bahamut.classId.CNJ] =
    {
        strength = 0.90,
        vitality = 0.95,
        dexterity = 0.95,
        intelligence = 1.00,
        mind = 1.10,
        piety = 1.06,
        primary = 'mind',
        secondary = 'piety',
    },
}
local defaultProfile =
{
    strength = 1,
    vitality = 1,
    dexterity = 1,
    intelligence = 1,
    mind = 1,
    piety = 1,
    primary = 'strength',
    secondary = 'vitality',
}
local jobBaseClass =
{
    [bahamut.jobId.MNK] = bahamut.classId.PUG,
    [bahamut.jobId.PLD] = bahamut.classId.GLA,
    [bahamut.jobId.WAR] = bahamut.classId.MRD,
    [bahamut.jobId.BRD] = bahamut.classId.ARC,
    [bahamut.jobId.DRG] = bahamut.classId.LNC,
    [bahamut.jobId.BLM] = bahamut.classId.THM,
    [bahamut.jobId.WHM] = bahamut.classId.CNJ,
}
local leftoverOrder = { 'vitality', 'strength', 'dexterity', 'mind', 'piety', 'intelligence' }

local function interpolate(anchors, level)
    if level <= anchors[1][1] then
        return anchors[1][2]
    end

    for index = 2, #anchors do
        local low, high = anchors[index - 1], anchors[index]
        if level <= high[1] then
            return low[2] + (high[2] - low[2]) * (level - low[1]) / (high[1] - low[1])
        end
    end

    return anchors[#anchors][2]
end

function bahamut.test.expectedStats(classId, level)
    local profile = profiles[jobBaseClass[classId] or classId] or defaultProfile
    level = math.max(level or 1, 1)

    local allocated = { strength = 0, vitality = 0, dexterity = 0, intelligence = 0, mind = 0, piety = 0 }
    if level >= 10 then
        local points = 5 + (level - 10)
        local cap = 3 + math.floor((level - 10) / 2)
        allocated[profile.primary] = math.min(cap, math.ceil(points / 2))
        allocated[profile.secondary] = math.min(cap, points - allocated[profile.primary])
        local left = points - allocated[profile.primary] - allocated[profile.secondary]
        for _, attribute in ipairs(leftoverOrder) do
            local add = math.min(cap - allocated[attribute], left)
            if add > 0 then
                allocated[attribute] = allocated[attribute] + add
                left = left - add
            end
        end
    end

    local curve = interpolate(attributeCurve, level)
    local function attribute(name)
        return math.floor(curve * profile[name] + allocated[name] + 0.5 + 1e-6)
    end

    local stats =
    {
        strength = attribute('strength'),
        vitality = attribute('vitality'),
        dexterity = attribute('dexterity'),
        intelligence = attribute('intelligence'),
        mind = attribute('mind'),
        piety = attribute('piety'),
    }
    stats.attack = interpolate(attackBaseCurve, level) + stats.strength * 2 / 3
    stats.gearDefense = interpolate(gearDefenseCurve, level)
    stats.defense = stats.gearDefense + 0.67 * stats.vitality
    stats.magic = 4.8 * level
    local reference = level - 1
    stats.expectedWeaponDamage = 7 + reference + 0.012 * reference * reference
    return stats
end

-- The spec runner has no native host, so every spec sees the mirror as
-- bahamut.stats.expectedForLevel. Framework files load before the specs.
bahamut.stats = bahamut.stats or {}
bahamut.stats.expectedForLevel = bahamut.stats.expectedForLevel or bahamut.test.expectedStats

return bahamut.test.expectedStats
