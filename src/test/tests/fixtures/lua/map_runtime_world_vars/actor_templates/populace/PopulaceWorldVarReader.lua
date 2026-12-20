-- Second dispatch of the world-var probe: the same character read back
-- through the world lookup, which serves getCharVar from the playersInWorld
-- snapshot rather than from the session.

local entity = {}

entity.onEventStarted = function(player, npc, triggerName)
    local world = getWorldManager():getActorInWorldByUniqueId('Aldric')
    WORLD_VAR_PROBE_READ = world:getCharVar('WorldVarProbe')
    player:endEvent()
end

return entity
