-----------------------------------
-- Template: Populace Linkshell Manager
-----------------------------------

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end


entity.createLinkshell = function(player, name, crest)
    getWorldManager():requestWorldLinkshellCreate(player, name, crest)
    return waitForSignal('ls_result')
end

entity.modifyLinkshell = function(player, name, crest)
    getWorldManager():requestWorldLinkshellModify(player, name, crest)
    return waitForSignal('ls_result')
end

entity.disbandLinkshell = function(player, name)
    getWorldManager():requestWorldLinkshellDisband(player, name)
    return waitForSignal('ls_result')
end

entity.onEventStarted = function(player, npc, triggerName)
    local hasNoActiveLS = false

    callClientFunction(player, 'eventTalkStep1', hasNoActiveLS)
    local command, lsName, crestId = callClientFunction(player, 'eventTalkStep2', hasNoActiveLS)

    if command == 3 then
        local result = entity.createLinkshell(player, lsName, crestId)
        if result == 0 then
            callClientFunction(player, 'eventTalkStepMakeupDone')
        elseif result == 1 then
            player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.NAME_ALREADY_USED, bahamut.messageType.SYSTEM) -- LS already exists
            callClientFunction(player, 'eventTalkStepBreakDone')
        elseif result == 3 then
            -- Create failed for another reason.
            callClientFunction(player, 'eventTalkStepBreakDone')
        end
    elseif command == 4 then
        local result = entity.modifyLinkshell(player, lsName, crestId)
        if result == 0 then
            callClientFunction(player, 'eventTalkStepModifyDone')
        else
            callClientFunction(player, 'eventTalkStepBreakDone')
        end
    elseif command == 5 then
        -- World answers 0 on success, 1 when the player is not the master or the
        -- shell is gone, and 3 on any other failure.
        local result = entity.disbandLinkshell(player, lsName)
        if result == 0 then
            player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.M25_LINKSHELL_HAS_BEEN_DISBANDED, bahamut.messageType.SYSTEM)
        end

        callClientFunction(player, 'eventTalkStepBreakDone')
    end

    player:endEvent()
end

return entity
