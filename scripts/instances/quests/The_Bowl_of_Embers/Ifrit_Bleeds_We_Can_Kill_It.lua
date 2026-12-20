-----------------------------------
-- Content: instanceRaidNormalIfrit
-- Raid: The Bowl of Embers (Hard), entered from the Amalj'aa beastman aetheryte
-- in Southern Thanalan. Eight players fight the retail Hard Ifrit
-- (enter_ifrit.xiv, ifrit_fight.xiv). The fight is ifrit.lua beside this file.
-----------------------------------

require('instances/quests/The_Bowl_of_Embers/ifrit')

local contentObject = bahamut.ifrit.newContent('hard', bahamut.instanceRaid.outcome('ifrit_hard'))

return contentObject
