function onEventStarted(player, actor, triggerName, linkshellName)
    getWorldManager():requestWorldLinkshellDisband(player, linkshellName)
    local result = waitForSignal('ls_result')
    if result ~= 0 then
        callClientFunction(player, 'eventTalkStepBreakDone')
    end

    player:endEvent()
end
