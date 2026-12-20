local entity = {}

entity.callClientFunction = function(player, functionName, ...)
    player:runEventFunction(functionName, ...)
    return coroutine.yield('_WAIT_EVENT', player)
end

entity.onEventStarted = function(player, npc, triggerName, seedValue)
    local choice = entity.callClientFunction(player, 'openChoice', triggerName, seedValue)
    player:runEventFunction('afterChoice', choice)
    player:endEvent()
end

return entity
