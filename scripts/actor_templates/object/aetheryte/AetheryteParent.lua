-----------------------------------
-- Template: Aetheryte Parent
-----------------------------------

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, aetheryte, triggerName)
    bahamut.aetheryte.attune(player, aetheryte:getActorClassId())

    -- Apply attunement after the menu park, never from the parking slice.
    local attuneDefinition = nil
    local attuneSpec = nil
    for _, questId in ipairs(
        {
            bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN,
            bahamut.quest.mainScenario.SOULS_GONE_WILD,
            bahamut.quest.mainScenario.COURT_IN_THE_SANDS,
        }) do
        if player:hasQuest(questId) == true then
            local definition = Quest.getByQuestId(questId)
            local activeQuest = player:getQuest(questId)
            if definition ~= nil and definition.onAetheryteAttune ~= nil and activeQuest ~= nil then
                attuneSpec = definition.onAetheryteAttune(player, activeQuest, aetheryte)
                if attuneSpec ~= nil then
                    attuneDefinition = definition
                end
            end

            break
        end
    end

    if player:getGuildleveDirector() ~= nil then
        bahamut.guildleve.handleActiveMenu(player, player:getGuildleveDirector())
    else
        bahamut.guildleve.claimPendingRegionalReward(player)
        entity.doNormalMenu(player, aetheryte)
    end

    -- The quest may be abandoned while the menu is parked.
    if attuneDefinition ~= nil and player:hasQuest(attuneDefinition.questId) == true then
        attuneDefinition:transition(player, attuneSpec)
        local activeQuest = player:getQuest(attuneDefinition.questId)
        if activeQuest ~= nil then
            activeQuest:updateENpcs()
        end
    end

    player:endEvent()
end

entity.doNormalMenu = function(player, aetheryte)
    local aetheryteId = aetheryte:getActorClassId()
    local childNodes = bahamut.aetheryte.parentLinks[aetheryteId]

    local listPosition = 1
    local activeChildNodes = { 0, 0, 0, 0, 0 }

    if childNodes ~= nil then
        if player:hasAetheryteNodeUnlocked(childNodes[1]) then
            activeChildNodes[listPosition] = childNodes[1]
            listPosition = listPosition + 1
        end

        if player:hasAetheryteNodeUnlocked(childNodes[2]) then
            activeChildNodes[listPosition] = childNodes[2]
            listPosition = listPosition + 1
        end

        if player:hasAetheryteNodeUnlocked(childNodes[3]) then
            activeChildNodes[listPosition] = childNodes[3]
            listPosition = listPosition + 1
        end

        if player:hasAetheryteNodeUnlocked(childNodes[4]) then
            activeChildNodes[listPosition] = childNodes[4]
            listPosition = listPosition + 1
        end

        if player:hasAetheryteNodeUnlocked(childNodes[5]) then
            activeChildNodes[listPosition] = childNodes[5]
            listPosition = listPosition + 1
        end
    end

    local showTeleportOptions = true
    if listPosition == 1 then
        showTeleportOptions = false
    end

    local choice = callClientFunction(player, 'eventAetheryteParentSelect', showTeleportOptions, player:getAnima(), activeChildNodes[1], activeChildNodes[2], activeChildNodes[3], activeChildNodes[4],
        activeChildNodes[5])

    if choice ~= nil then
        -- Initialize the guildleve.
        if choice == -1 then
            entity.doLevequestInit(player, aetheryte)
            -- Set the home point.
        elseif choice == -2 then
            player:setHomePoint(aetheryteId)
            callClientFunction(player, 'eventAetheryteParentDesion', aetheryteId)
            -- Show faction standings.
        elseif choice == -3 then
            player:sendGameMessage(player, aetheryte, 124, bahamut.messageType.SYSTEM)
            player:sendGameMessage(player, aetheryte, 125, bahamut.messageType.SYSTEM, 1, 15)
            player:sendGameMessage(player, aetheryte, 126, bahamut.messageType.SYSTEM, 2, 10)
            player:sendGameMessage(player, aetheryte, 127, bahamut.messageType.SYSTEM, 3, 5)
            -- Teleport to the selected gate.
        elseif choice > 0 then
            -- A choice past the populated count reads a zero placeholder
            -- slot. Warping to id 0 fails the whole action batch.
            local destinationAetheryteId = activeChildNodes[choice]
            if destinationAetheryteId ~= nil and destinationAetheryteId ~= 0 then
                getWorldManager():warpToAetheryte(player, destinationAetheryteId, aetheryteId)
            end
        end
    end
end

entity.doLevequestInit = function(player, aetheryte)
    bahamut.guildleve.selectAtCamp(player)
end

return entity
