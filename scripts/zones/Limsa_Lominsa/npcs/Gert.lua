-----------------------------------
-- NPC: Gert
-- Actor Class ID: 1500004
-- Lower Decks ferry boarding.
-----------------------------------

---@type BahamutActorScript
local entity = {}

bahamut.ferry.registerBoardingTopic(1500004)

function entity.onEventStarted(player, npc)
    bahamut.ferry.talk(player, npc)
end

return entity
