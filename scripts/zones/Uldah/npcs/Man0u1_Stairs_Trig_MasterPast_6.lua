-----------------------------------
-- NPC: Man0u1 Stairs Trig Master Past 6
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    local routeName = npc.actorName or 'Man0u1_Stairs_Trig_MasterPast_6'

    if bahamut.questDispatch.tryRouteEvent(player, npc, routeName) then
        player:endEvent()
        return
    end

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, npc.actorName or 'Man0u1_Stairs_Trig_MasterPast_6', player:getEventName())
    player:endEvent()
end

return entity
