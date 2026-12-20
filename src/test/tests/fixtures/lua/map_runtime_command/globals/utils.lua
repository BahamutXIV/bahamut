function printf(...)
end

function callClientFunction(player, functionName, ...)
    player:runEventFunction(functionName, ...)
    return coroutine.yield('_WAIT_EVENT', player)
end

function wait(seconds)
end

function waitForSignal(signal)
    return coroutine.yield('_WAIT_SIGNAL', signal)
end
