-----------------------------------
-- Content: SimpleContentGcLesserIfrit
-- Quest: It Kills with Fire, step 5, zone 240
-- Wiki: https://bahamut.miraheze.org/wiki/It_Kills_with_Fire
-- Ifrit (Normal) in the Bowl of Embers: a party of up to four fights Ifrit
-- through his rage and one infernal nail phase ending in Hellfire. The fight
-- and the version's numbers are in ifrit.lua beside this file.
-----------------------------------

require('instances/quests/The_Bowl_of_Embers/ifrit')

local contentObject = bahamut.ifrit.newContent('normal', bahamut.itKillsWithFire.outcome)

return contentObject
