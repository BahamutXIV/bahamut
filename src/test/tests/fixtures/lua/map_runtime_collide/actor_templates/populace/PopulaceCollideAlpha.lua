-- Beta loads later and overwrites globalData but cannot overwrite localData.
local localData = { [111] = true }
globalData = { [111] = true }

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    SYNTH_LOCAL_OWN = (localData[111] ~= nil) and 1 or 0
    SYNTH_LOCAL_OTHER = (localData[222] ~= nil) and 1 or 0
    SYNTH_GLOBAL_OWN = (globalData[111] ~= nil) and 1 or 0
    SYNTH_GLOBAL_OTHER = (globalData[222] ~= nil) and 1 or 0
    player:endEvent()
end

return entity
