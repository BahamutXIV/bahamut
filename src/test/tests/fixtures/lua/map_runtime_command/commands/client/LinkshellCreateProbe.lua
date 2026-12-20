function onEventStarted(player, actor, triggerName, linkshellName, crestId)
    if linkshellName == 'Foreground' then
        coroutine.yield('_WAIT_EVENT', player)
        player:endEvent()
        return
    end

    getWorldManager():requestWorldLinkshellCreate(player, linkshellName, crestId)
    local result = waitForSignal('ls_result')
    if result == 0 then
        callClientFunction(player, 'eventTalkStepMakeupDone')
    else
        callClientFunction(player, 'eventTalkStepBreakDone')
    end

    player:endEvent()
end
