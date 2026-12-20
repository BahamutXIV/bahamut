-----------------------------------
-- Template: Populace Halloween Trans
-- Client callbacks: xivl-client-scripts:docs/impish-impositions-client-contract.md.
-----------------------------------
---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onSpawn = function(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, npc.actorName, false)
end

entity.onEventStarted = function(player, npc)
    bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName)
    player:endEvent()
end

entity.onEventUpdate = function(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(player, npc, npc.actorName, player:getEventName())
    player:endEvent()
end

return entity
