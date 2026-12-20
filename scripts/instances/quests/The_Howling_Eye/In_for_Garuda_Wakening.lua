-----------------------------------
-- Content: SimpleContentGcLesserGaruda
-- Quest: In for Garuda Wakening, zone 239
-- Garuda (Normal) in the Howling Eye; the fight is bahamut.garuda.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

local contentObject = bahamut.garuda.newContent('normal', bahamut.instanceRaid.outcome('garuda_normal'))

return contentObject
