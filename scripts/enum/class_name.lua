-----------------------------------
-- Class and Job Identities
-- GENERATED from data/enums/class_name.yaml; names pinned in data/enums/class_name.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.classId
bahamut.classId =
{
    PUG = 2,
    GLA = 3,
    MRD = 4,
    ARC = 7,
    LNC = 8,
    MNK = 15,
    PLD = 16,
    WAR = 17,
    BRD = 18,
    DRG = 19,
    THM = 22,
    CNJ = 23,
    BLM = 26,
    WHM = 27,
    CRP = 29,
    BSM = 30,
    ARM = 31,
    GSM = 32,
    LTW = 33,
    WVR = 34,
    ALC = 35,
    CUL = 36,
    MIN = 39,
    BTN = 40,
    FSH = 41,
}

---@enum bahamut.jobId
bahamut.jobId =
{
    MNK = 15,
    PLD = 16,
    WAR = 17,
    BRD = 18,
    DRG = 19,
    BLM = 26,
    WHM = 27,
}

---@enum bahamut.className
bahamut.className =
{
    [ 2] = { 'PUG', 'Pugilist' },
    [ 3] = { 'GLA', 'Gladiator' },
    [ 4] = { 'MRD', 'Marauder' },
    [ 7] = { 'ARC', 'Archer' },
    [ 8] = { 'LNC', 'Lancer' },
    [22] = { 'THM', 'Thaumaturge' },
    [23] = { 'CNJ', 'Conjurer' },
    [29] = { 'CRP', 'Carpenter' },
    [30] = { 'BSM', 'Blacksmith' },
    [31] = { 'ARM', 'Armorer' },
    [32] = { 'GSM', 'Goldsmith' },
    [33] = { 'LTW', 'Leatherworker' },
    [34] = { 'WVR', 'Weaver' },
    [35] = { 'ALC', 'Alchemist' },
    [36] = { 'CUL', 'Culinarian' },
    [39] = { 'MIN', 'Miner' },
    [40] = { 'BTN', 'Botanist' },
    [41] = { 'FSH', 'Fisher' },
}

-- The third field is the job's base class id.
---@enum bahamut.jobName
bahamut.jobName =
{
    [15] = { 'MNK', 'Monk', 2 },
    [16] = { 'PLD', 'Paladin', 3 },
    [17] = { 'WAR', 'Warrior', 4 },
    [18] = { 'BRD', 'Bard', 7 },
    [19] = { 'DRG', 'Dragoon', 8 },
    [26] = { 'BLM', 'Black Mage', 22 },
    [27] = { 'WHM', 'White Mage', 23 },
}
