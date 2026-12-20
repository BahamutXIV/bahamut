-- First dispatch of the world-var probe: a normal mid-session char var
-- write, drained through the PlayerSetVar action.

local entity = {}

entity.onEventStarted = function(player, npc, triggerName)
    player:setCharVar('WorldVarProbe', 7)
    player:endEvent()
end

return entity
