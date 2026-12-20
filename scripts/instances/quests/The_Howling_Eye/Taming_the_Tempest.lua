-----------------------------------
-- Content: instanceRaidNormalGaruda
-- Quest: Taming the Tempest (Sum6g0), zone 239
-- Garuda (Hard) in the Howling Eye; the fight is bahamut.garuda.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

local contentObject = bahamut.garuda.newContent('hard', bahamut.instanceRaid.outcome('garuda_hard'))

return contentObject
