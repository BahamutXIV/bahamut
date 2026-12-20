-- A Kick handshake carries no result from the preceding EventUpdate.

local entity = {}

entity.onEventStarted = function(player, npc, triggerName)
end

entity.onEventUpdate = function(player, npc)
    EVENT_RESULT_STALE_BEFORE_PARK = player:getEventResult()
    player:kickEvent(npc, 'staleEventB')
    coroutine.yield('_WAIT_EVENT', player)
    EVENT_RESULT_STALE_RESUMED = 1
    EVENT_RESULT_STALE_AFTER_RESUME = player:getEventResult()
    player:endEvent()
end

return entity
