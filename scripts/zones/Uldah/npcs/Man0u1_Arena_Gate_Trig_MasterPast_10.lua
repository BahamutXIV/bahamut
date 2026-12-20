-----------------------------------
-- NPC: Man0u1 Arena Gate Trig Master Past 10
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    local routeName = npc.actorName or 'Man0u1_Arena_Gate_Trig_MasterPast_10'

    if bahamut.questDispatch.tryRouteEvent(player, npc, routeName) then
        player:endEvent()
        return
    end

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, npc.actorName or 'Man0u1_Arena_Gate_Trig_MasterPast_10', player:getEventName())
    player:endEvent()
end

return entity
