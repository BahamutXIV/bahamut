GLOBAL_LOAD_COUNT = (GLOBAL_LOAD_COUNT or 0) + 1
GLOBAL_PRELOAD_VALUE = 42

function wait(seconds)
    return coroutine.yield('_WAIT_TIME', seconds)
end

function waitForSignal(signal)
    return coroutine.yield('_WAIT_SIGNAL', signal)
end

function waitForEvent(player)
    local result, detail = coroutine.yield('_WAIT_EVENT', player)
    return result, detail
end

function callClientFunction(player, functionName, ...)
    player:runEventFunction(functionName, ...)
    return coroutine.yield('_WAIT_EVENT', player)
end

function kickEventContinue(player, actor, trigger, ...)
    player:kickEvent(actor, trigger, ...)
    return coroutine.yield('_WAIT_EVENT', player)
end

function runClientFunctionFlow(player)
    local result, detail = callClientFunction(player, 'openChoice', 12, 'start')
    player:runEventFunction('afterChoice', result, detail)
    return result, detail
end

function runCompositeEventResultFlow(player)
    local itemOffer, syntheticNil, pair, shortValue =
        callClientFunction(player, 'openComposite')
    player:runEventFunction(
        'afterComposite',
        itemOffer.actorId,
        itemOffer.offerSlot,
        itemOffer.offerPackageId,
        itemOffer.unknown1,
        itemOffer.seekSlot,
        itemOffer.seekPackageId,
        itemOffer.unknown2,
        syntheticNil,
        pair.item1,
        pair.item2,
        shortValue)
    return shortValue
end

function runDelegateEventFlow(player, defaultActor)
    local result = callClientFunction(
        player,
        'delegateEvent',
        player,
        defaultActor,
        'defaultTalkWithAlaire_001',
        nil,
        nil,
        nil)
    player:runEventFunction('afterDelegate', result)
    return result
end

function runKickEventContinueFlow(player, actor)
    local result = kickEventContinue(player, actor, 'noticeEvent', true)
    player:runEventFunction('afterKick', result)
    return result
end
