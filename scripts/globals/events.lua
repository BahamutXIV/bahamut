-----------------------------------
-- Events
-- Event/coroutine verbs content reads as language: wait, signal, and
-- client-delegate helpers every quest and director file calls bare.
-----------------------------------

bahamut = bahamut or {}

function attentionMessage(player, textId, ...)
    player:sendGameMessage(getWorldMaster(), textId, bahamut.messageType.SYSTEM, ...)
    player:sendUserData('attention', getWorldMaster(), '', textId, ...)
end

function kickEventContinue(player, actor, trigger, ...)
    player:kickEvent(actor, trigger, ...)
    return coroutine.yield('_WAIT_EVENT', player)
end

function callClientFunction(player, functionName, ...)
    player:runEventFunction(functionName, ...)
    return coroutine.yield('_WAIT_EVENT', player)
end

function dismissNowLoadingVeil(player, questActor)
    return callClientFunction(player, 'delegateEvent', player, questActor, 'questBaseRewardSeting')
end

function wait(seconds)
    return coroutine.yield('_WAIT_TIME', seconds)
end

function waitForSignal(signal)
    return coroutine.yield('_WAIT_SIGNAL', signal)
end

function waitForSignalOr(signal, alternateSignal)
    return coroutine.yield('_WAIT_SIGNAL',
        {
            signal = signal,
            alternateSignal = alternateSignal,
        })
end

function sendSignal(signal)
    getLuaInstance():onSignal(signal)
end
