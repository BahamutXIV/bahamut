-----------------------------------
-- NPC: Mytesyn
-- Actor Class ID: 1000167
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Mytesyn', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Mytesyn') then
        player:endEvent()
        return
    end

    local defaultSea = getStaticActor('DftSea')

    -- The inn desk opens once The Ink Thief's errand is done; before that
    -- Mytesyn answers with his normal line.
    if not player:hasCompletedQuest(bahamut.quest.side.THE_INK_THIEF) then
        callClientFunction(player, 'delegateEvent', player, defaultSea, 'defaultTalkWithMytesyn_001', nil, nil, nil)
        player:endEvent()
        return
    end

    local choice = callClientFunction(player, 'delegateEvent', player, defaultSea, 'defaultTalkWithInn_Desk', nil, nil, nil)

    if choice == 1 then
        getWorldManager():changeZone(player, nil, 0, 15, -160.048, 0.000, -165.737, 0.000, 244)
    elseif choice == 2 then
        if player:getHomePointInn() ~= 1 then
            player:setHomePointInn(1)
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.SECONDARY_HOME_POINT_SET, bahamut.messageType.SYSTEM, 1070)   -- Secondary homepoint set to the Mizzenmast
        else
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.SECONDARY_HOME_POINT_ALREADY_SET, bahamut.messageType.SYSTEM) -- This inn is already your Secondary Homepoint
        end
    end

    player:endEvent()
end

return entity
