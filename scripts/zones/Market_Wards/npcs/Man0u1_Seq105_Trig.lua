-----------------------------------
-- NPC: Man0u1 Seq105 Trig
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    local routeName = npc.actorName or 'Man0u1_Seq105_Trig'

    if bahamut.questDispatch.tryRouteEvent(player, npc, routeName) then
        player:endEvent()
        return
    end

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, npc.actorName or 'Man0u1_Seq105_Trig', player:getEventName())
    player:endEvent()
end

return entity
