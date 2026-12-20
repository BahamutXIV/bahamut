-----------------------------------
-- NPC: Man0u1 Malnourished Midlander Master Past 4
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    local routeName = npc.actorName or 'Man0u1_Malnourished_Midlander_MasterPast_4'

    if bahamut.questDispatch.tryRouteEvent(player, npc, routeName) then
        player:endEvent()
        return
    end

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, npc.actorName or 'Man0u1_Malnourished_Midlander_MasterPast_4', player:getEventName())
    player:endEvent()
end

return entity
