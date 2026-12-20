-- This template loads after Alpha and overwrites globalData.
local localData = { [222] = true }
globalData = { [222] = true }

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    player:endEvent()
end

return entity
