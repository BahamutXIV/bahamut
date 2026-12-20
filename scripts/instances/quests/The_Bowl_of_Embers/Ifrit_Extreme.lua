-----------------------------------
-- Content: instanceRaidHyperIfrit
-- Raid: The Bowl of Embers (Extreme), entered from the Amalj'aa beastman
-- aetheryte in Southern Thanalan after a Hard clear. Three nail phases and
-- the horns' regrowth. The fight is ifrit.lua beside this file.
-----------------------------------

require('instances/quests/The_Bowl_of_Embers/ifrit')

local contentObject = bahamut.ifrit.newContent('extreme', bahamut.instanceRaid.outcome('ifrit_extreme'))

return contentObject
