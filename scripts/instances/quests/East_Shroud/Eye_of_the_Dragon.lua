-----------------------------------
-- Content: SimpleContentDrg0j101
-- Quest: Eye of the Dragon phase 1, zone 151
-- Wiki: https://bahamut.miraheze.org/wiki/Eye_of_the_Dragon
-- Defeat the ironshell and three crabfishers.
-- The listed polearm and magic damage weakness is not modeled
-- (xivl-captures:studies/gamerescape-tables/derived/mobs.csv).
-----------------------------------

local simpleQuestDuty = require('globals/simple_quest_duty')

local content = simpleQuestDuty(
    {
        name = 'SimpleContentDrg0j101',
        questId = bahamut.quest.job.dragoon.EYE_OF_THE_DRAGON,
        battleProg = 10,
        retryPhase = 1,
        enemyName = bahamut.displayName.IRONSHELL,
        boundary = { x = 1467.4, z = -898.0 },
        eject = { x = 1492.0, y = 15.500, z = -897.0, rot = -1.35 },
        targets =
        {
            bahamut.battleNpcSpawn.EAST_SHROUD.IRONSHELL_1,
            bahamut.battleNpcSpawn.EAST_SHROUD.CRABFISHER_1,
            bahamut.battleNpcSpawn.EAST_SHROUD.CRABFISHER_2,
            bahamut.battleNpcSpawn.EAST_SHROUD.CRABFISHER_3,
        },
    })

return content
