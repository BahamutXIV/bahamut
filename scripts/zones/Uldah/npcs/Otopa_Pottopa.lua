-----------------------------------
-- NPC: Otopa Pottopa
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, npc.actorName or 'Otopa_Pottopa', false)
end

function entity.onEventStarted(player, npc, triggerName)
    local routeName = npc.actorName or 'Otopa_Pottopa'

    if bahamut.questDispatch.tryRouteEvent(player, npc, routeName) then
        player:endEvent()
        return
    end

    local defaultWil = getStaticActor('DftWil')
    -- The inn desk opens once any city's inn-unlock errand is done; before
    -- that Otopa Pottopa answers with his normal line.
    local innUnlocked = player:hasCompletedQuest(bahamut.quest.side.WASTE_NOT_WANT_NOT) or
        player:hasCompletedQuest(bahamut.quest.side.THE_INK_THIEF) or
        player:hasCompletedQuest(bahamut.quest.side.RING_OF_DECEIT)
    callClientFunction(player, 'delegateEvent', player, defaultWil,
        innUnlocked and 'defaultTalkWithInn_Desk' or 'defaultTalkWithOtopapottopa_001', nil, nil, nil)

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, npc.actorName or 'Otopa_Pottopa', player:getEventName())
    player:endEvent()
end

return entity
