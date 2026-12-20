-----------------------------------
-- Template: Aetheryte Child
-----------------------------------

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, aetheryte, triggerName)
    bahamut.aetheryte.attune(player, aetheryte:getActorClassId())

    if player:getGuildleveDirector() ~= nil then
        bahamut.guildleve.handleActiveMenu(player, player:getGuildleveDirector())
    else
        bahamut.guildleve.claimPendingRegionalReward(player)
        entity.doNormalMenu(player, aetheryte)
    end

    player:endEvent()
end

entity.doNormalMenu = function(player, aetheryte)
    local aetheryteId = aetheryte:getActorClassId()
    local parentNode = bahamut.aetheryte.childLinks[aetheryteId]
    local animaCost = 0
    if player.aetheryteGateCosts ~= nil then
        animaCost = player.aetheryteGateCosts[aetheryteId] or 0
    end

    local menuChoice = callClientFunction(player, 'eventAetheryteChildSelect', true, parentNode, player:getAnima(), animaCost)

    -- Teleport to the selected destination.
    if menuChoice == 2 then
        if parentNode ~= nil and player:hasAetheryteNodeUnlocked(parentNode) then
            getWorldManager():warpToAetheryte(player, parentNode, aetheryteId)
        end

        -- Initialize the guildleve.
    elseif menuChoice == -1 then
        entity.doLevequestInit(player, aetheryte)
        -- Set the home point.
    elseif menuChoice == -2 then
        player:setHomePoint(aetheryteId)
        callClientFunction(player, 'eventAetheryteChildDesion', aetheryteId)
        -- Show faction standings.
    elseif menuChoice == -3 then
        player:sendGameMessage(player, aetheryte, 27, bahamut.messageType.SYSTEM)
        player:sendGameMessage(player, aetheryte, 28, bahamut.messageType.SYSTEM, 1, 15)
        player:sendGameMessage(player, aetheryte, 29, bahamut.messageType.SYSTEM, 2, 10)
        player:sendGameMessage(player, aetheryte, 30, bahamut.messageType.SYSTEM, 3, 5)
    end
end

entity.doLevequestInit = function(player, aetheryte)
    bahamut.guildleve.selectAtCamp(player)
end

return entity
