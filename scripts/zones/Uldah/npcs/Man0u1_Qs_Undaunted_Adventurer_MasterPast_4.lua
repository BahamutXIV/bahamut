-----------------------------------
-- NPC: Man0u1 Qs Undaunted Adventurer Master Past 4
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    local routeName = npc.actorName or 'Man0u1_Qs_Undaunted_Adventurer_MasterPast_4'

    if bahamut.questDispatch.tryRouteEvent(player, npc, routeName) then
        player:endEvent()
        return
    end

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, npc.actorName or 'Man0u1_Qs_Undaunted_Adventurer_MasterPast_4', player:getEventName())
    player:endEvent()
end

return entity
