-----------------------------------
-- Template: Populace Flying Ship
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    bahamut.airship.handleEntry(player, npc)
end

return entity
