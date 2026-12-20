-----------------------------------
-- NPC: Hob Master Past 1
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Hob_MasterPast_1') then
        player:endEvent()
        return
    end

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, 'Hob_MasterPast_1', player:getEventName())
    player:endEvent()
end

return entity
