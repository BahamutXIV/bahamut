local man0u0Quest = { actorId = 2952790017 }

function kickEventContinue(player, actor, trigger, ...)
    player:kickEvent(actor, trigger, ...)
    return coroutine.yield('_WAIT_EVENT', player)
end

function callClientFunction(player, functionName, ...)
    player:runEventFunction(functionName, ...)
    return coroutine.yield('_WAIT_EVENT', player)
end

function onEventStarted(player, actor, eventName)
    if eventName == 'commandKick' then
        player:kickCommandEvent(0xA0F055F7, 'commandContinue')
        coroutine.yield('_WAIT_EVENT', player)
        local choice = callClientFunction(player, 'delegateCommand')
        player:runEventFunction('afterCommandKick', choice)
        player:endEvent()
        return
    end

    if eventName ~= 'noticeEvent' then
        player:endEvent()
        return
    end

    local noticeResult = kickEventContinue(player, actor, 'noticeContinue', 'noticeEvent')
    local delegateResult = callClientFunction(
        player,
        'delegateEvent',
        player,
        man0u0Quest,
        'processTtrBtl002',
        nil,
        nil,
        nil)
    player:runEventFunction('afterQuestDirector', noticeResult, delegateResult)
    player:endEvent()
end
