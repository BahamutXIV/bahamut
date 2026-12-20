-----------------------------------
-- NPC: Sylviel
-- Actor Class ID: 1500109
-- Vesper Bay ferry boarding.
-----------------------------------

---@type BahamutActorScript
local entity = {}

bahamut.ferry.registerBoardingTopic(1500109)

function entity.onEventStarted(player, npc)
    bahamut.ferry.talk(player, npc)
end

return entity
