-----------------------------------
-- NPC: Kopuru Fupuru
-- Actor Class ID: 1002047
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Kopuru_Fupuru', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Kopuru_Fupuru') then
        player:endEvent()
        return
    end

    local defaultWil = getStaticActor('DftWil')
    local choice = callClientFunction(player, 'delegateEvent', player, defaultWil, 'defaultTalkWithInn_Desk_2', nil, nil, nil)

    if choice == 1 then
        getWorldManager():changeZone(player, nil, 0, 15, 0.048, 0.000, -5.737, 0.000, 244)
    elseif choice == 2 then
        if player:getHomePointInn() ~= 3 then
            player:setHomePointInn(3)
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.SECONDARY_HOME_POINT_SET, bahamut.messageType.SYSTEM, 3071)   -- Secondary homepoint set to the Hourglass
        else
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.SECONDARY_HOME_POINT_ALREADY_SET, bahamut.messageType.SYSTEM) -- This inn is already your Secondary Homepoint
        end
    end

    player:endEvent()
end

return entity
