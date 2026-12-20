-----------------------------------
-- NPC: Man0u1 Maddened Miner Master Past 5
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    local routeName = npc.actorName or 'Man0u1_Maddened_Miner_MasterPast_5'

    if triggerName ~= 'talkDefault' and string.sub(triggerName or '', 1, 12) ~= 'emoteDefault' then
        player:endEvent()
        return
    end

    if bahamut.questDispatch.tryRouteEvent(player, npc, routeName) then
        player:endEvent()
        return
    end

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, npc.actorName or 'Man0u1_Maddened_Miner_MasterPast_5', player:getEventName())
    player:endEvent()
end

return entity
