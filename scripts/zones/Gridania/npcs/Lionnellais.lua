-----------------------------------
-- NPC: Lionnellais
-- Actor Class ID: 1500055
-- Gridania airship boarding attendant.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    if player:getEventName() == bahamut.airship.sceneEventName then
        player:endEvent()
        return
    end

    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Lionnellais') then
        player:endEvent()
        return
    end

    bahamut.airship.handleEntry(player, npc)
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, 'Lionnellais', player:getEventName())
    player:endEvent()
end

return entity
