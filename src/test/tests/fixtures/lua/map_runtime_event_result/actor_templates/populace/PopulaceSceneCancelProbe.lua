-- A cancelled client call resumes the script, which reads it from the player.

local entity = {}

entity.onEventStarted = function(player, npc, triggerName)
    player:runEventFunction('probe')
    coroutine.yield('_WAIT_EVENT', player)
    SCENE_CANCEL_PROBE_SEEN = player:isSceneCancelled() and 1 or 0
    player:endEvent()
end

return entity
