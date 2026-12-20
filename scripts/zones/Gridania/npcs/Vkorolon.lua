-----------------------------------
-- NPC: Vkorolon
-- Actor Class ID: 1000458
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Vkorolon', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Vkorolon') then
        player:endEvent()
        return
    end

    local defaultFst = getStaticActor('DftFst')

    -- switchEvent answers (nav, index): index is the 1-based row, and Quit
    -- answers nav -1 with no row.
    local nav, result = callClientFunction(player, 'switchEvent', defaultFst, defaultFst, nil, nil, 1, 1, 0x3f1)

    if nav ~= 0 then
        player:endEvent()
        return
    elseif result == 1 then
        local choice = callClientFunction(player, 'delegateEvent', player, defaultFst, 'defaultTalkWithInn_Desk', nil, nil, nil)

        if choice == 1 then
            getWorldManager():changeZone(player, nil, 0, 15, 160.048, 0.000, 154.263, 0.000, 244)
        elseif choice == 2 then
            if player:getHomePointInn() ~= 2 then
                player:setHomePointInn(2)
                player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.SECONDARY_HOME_POINT_SET, bahamut.messageType.SYSTEM, 2075)   -- Secondary homepoint set to the Roost
            else
                player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.SECONDARY_HOME_POINT_ALREADY_SET, bahamut.messageType.SYSTEM) -- This inn is already your Secondary Homepoint
            end
        end
    else
        callClientFunction(player, 'delegateEvent', player, defaultFst, 'defaultTalkWithVkorolon_001', -1, -1)
    end

    player:endEvent()
end

return entity
