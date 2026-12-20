-----------------------------------
-- Template: Map Object Ship Route Land
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0, 0, 0
end

-- A route-land object joins its window in the phase it is already in.
entity.onSpawn = function(player, npc)
    bahamut.ferry.playRouteLandAnimation(player, npc)
end

entity.onEventStarted = function(player, npc, triggerName)
    bahamut.ferry.playRouteLandAnimation(player, npc)
    player:endEvent()
end

return entity
