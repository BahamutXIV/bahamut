-----------------------------------
-- Template: Object Bed
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onSpawn = function(player, npc)
    if bahamut and bahamut.questDispatch then
        bahamut.questDispatch.applySpawnGraphic(
            player, npc, npc.actorName, false)
    end
end

entity.onEventStarted = function(player, npc, triggerName)
    if bahamut and bahamut.questDispatch and
        bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    local choice = callClientFunction(player, 'askLogout', player)

    if choice == 2 then
        player:changeState(bahamut.actorState.SITTING_ONOBJ)
        player:endEvent()
        bahamut.innDream.recordBedLogout(player)
        player:quitGame()
        return
    elseif choice == 3 then
        player:changeState(bahamut.actorState.SITTING_ONOBJ)
        player:endEvent()
        bahamut.innDream.recordBedLogout(player)
        player:logout()
        return
    end

    player:endEvent()
end

entity.onEventUpdate = function(player, npc)
    if bahamut and bahamut.questDispatch then
        bahamut.questDispatch.tryRouteEventFinish(
            player, npc, npc.actorName, player:getEventName())
    end

    player:endEvent()
end

return entity
