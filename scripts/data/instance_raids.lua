-----------------------------------
-- Instance Raid Catalog
-- The primal raid definitions and the coffer loot sets.
-----------------------------------

bahamut = bahamut or {}
bahamut.instanceRaid = bahamut.instanceRaid or {}

-- The primal's weapons, one per class (PGL GLA MRD ARC LNC CNJ THM). A coffer
-- holds cofferLootCount different ones for the whole party.
bahamut.instanceRaid.lootSets =
{
    ifrit = { 4020010, 4030507, 4040109, 4070309, 4080007, 5020216, 5030110 },
    garuda = { 4020407, 4030607, 4040507, 4070407, 4080507, 5020407, 5030407 },
}
bahamut.instanceRaid.cofferLootCount = 2

-- Re-challenge lockout after a raid ends, per raid (CALIBRATION).
bahamut.instanceRaid.winLockoutSeconds = 15 * 60
bahamut.instanceRaid.lossLockoutSeconds = 5 * 60

-- Each raid: contentId (xtx/raidDungeon row), the content area and its
-- director, the arena entry and the exit, the party gate, the reward and the
-- coffer's loot set. timerSlot is the client's 0-based retry timer for the
-- raid (xivl-client-scripts:docs/myplayer-timer-consumers.md), saved in the
-- matching chara_timers column; a quest raid has none and is never locked.
-- Every entrant has completed one of the requiresQuest quests.
-- Hard and Extreme of each primal share the arena and the entry of their
-- quest version (enter_ifrit.xiv for the Bowl of Embers).
bahamut.instanceRaid.defs =
{
    ifrit_hard =
    {
        contentId = 3,
        zoneId = bahamut.zone.THE_BOWL_OF_EMBERS,
        areaName = 'instanceRaidNormalIfrit',
        actor = 'The_Bowl_of_Embers/Ifrit_Bleeds_We_Can_Kill_It',
        director = 'InstanceRaid/InstanceRaidNormalIfrit',
        limitSeconds = 30 * 60,
        cutscene = 'sum6a000',
        cutsceneQuest = 110627,
        music = 7,
        battleMusic = 23,
        entry = { x = 2508.8, y = 247.0, z = 2211.2, rot = 1.56, spawnType = 0x10 },
        exit = { x = 1506.872, y = 282.0, z = 1295.155, rot = 0.54, zoneId = bahamut.zone.SOUTHERN_THANALAN, spawnType = 2 },
        partySize = 8,
        minLevel = 45,
        requiresQuest =
        {
            bahamut.quest.grandCompany.maelstrom.IT_KILLS_WITH_FIRE_LIMSA_LOMINSA,
            bahamut.quest.grandCompany.twinAdder.IT_KILLS_WITH_FIRE_GRIDANIA,
            bahamut.quest.grandCompany.immortalFlames.IT_KILLS_WITH_FIRE_ULDAH,
        },
        timerSlot = 2,
        rewardItem = 11000351,
        coffer = true,
        lootSet = 'ifrit',
        centre = { x = 2526.600, y = 248.340, z = 2208.060 },
    },
    -- No cutscene belongs to Extreme: InstanceRaidBaseClass.startEvent skips
    -- the scene for "none".
    ifrit_extreme =
    {
        contentId = 14,
        zoneId = bahamut.zone.THE_BOWL_OF_EMBERS,
        areaName = 'instanceRaidHyperIfrit',
        actor = 'The_Bowl_of_Embers/Ifrit_Extreme',
        director = 'InstanceRaid/InstanceRaidHyperIfrit',
        limitSeconds = 30 * 60,
        cutscene = 'none',
        cutsceneQuest = 110627,
        music = 7,
        battleMusic = 23,
        entry = { x = 2508.8, y = 247.0, z = 2211.2, rot = 1.56, spawnType = 0x10 },
        exit = { x = 1506.872, y = 282.0, z = 1295.155, rot = 0.54, zoneId = bahamut.zone.SOUTHERN_THANALAN, spawnType = 2 },
        partySize = 8,
        minLevel = 50,
        rewardItem = 11000351,
        -- Extreme opens after a Hard clear, in place of Sum6a0's completion.
        requiresClear = 'ifrit_hard',
        timerSlot = 13,
        coffer = true,
        lootSet = 'ifrit',
        centre = { x = 2526.600, y = 248.340, z = 2208.060 },
    },
    garuda_normal =
    {
        contentId = 12,
        zoneId = bahamut.zone.THE_HOWLING_EYE,
        areaName = 'SimpleContentGcLesserGaruda',
        actor = 'The_Howling_Eye/In_for_Garuda_Wakening',
        director = 'InstanceRaid/InstanceRaidLesserGaruda',
        limitSeconds = 30 * 60,
        cutscene = 'sum6g000',
        music = 7,
        battleMusic = 23,
        entry = { x = 1492.225, y = 302.065, z = -252.857, rot = 1.615, spawnType = 0x10 },
        exit = { x = 1006.0, y = 299.0, z = -66.0, rot = 2.4, zoneId = bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS, spawnType = 2 },
        partySize = 8,
        minLevel = 40,
    },
    garuda_hard =
    {
        contentId = 11,
        zoneId = bahamut.zone.THE_HOWLING_EYE,
        areaName = 'instanceRaidNormalGaruda',
        actor = 'The_Howling_Eye/Taming_the_Tempest',
        director = 'InstanceRaid/InstanceRaidNormalGaruda',
        limitSeconds = 30 * 60,
        cutscene = 'sum6g000',
        cutsceneQuest = 110867,
        music = 7,
        battleMusic = 23,
        entry = { x = 1492.225, y = 302.065, z = -252.857, rot = 1.615, spawnType = 0x10 },
        exit = { x = 1006.0, y = 299.0, z = -66.0, rot = 2.4, zoneId = bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS, spawnType = 2 },
        partySize = 8,
        -- No In for Garuda Wakening gate until every company can finish it.
        minLevel = 45,
        timerSlot = 10,
        rewardItem = 11000352,
        coffer = true,
        lootSet = 'garuda',
        -- Garuda's casket is the egg (b919), not Ifrit's gold one.
        cofferClass = 1200157,
        centre = { x = 1504.0, y = 302.0, z = -256.0 },
    },
}
