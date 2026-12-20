-- Interface probe: mirrors PopulaceStandard.onEventUpdate so a real packet reaches
-- the real quest_dispatch route, proving the client result lands in a
-- registered section's completion handler rather than only in the binding.

local entity = {}

entity.onEventStarted = function(player, npc, triggerName)
end

entity.onEventUpdate = function(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, npc.actorName, player:getEventName())
    player:endEvent()
end

return entity
