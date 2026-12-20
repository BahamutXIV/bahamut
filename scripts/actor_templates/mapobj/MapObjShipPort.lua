-----------------------------------
-- Template: Map Object Ship Port
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

-- A dock joins its cycle in the phase it is already in. An airship dock and a
-- ferry dock each answer only to their own placements.
local function playDock(player, npc)
    bahamut.airship.playDockAnimation(player, npc)
    bahamut.ferry.playDockAnimation(player, npc)
end

entity.onSpawn = function(player, npc)
    playDock(player, npc)
end

entity.onEventStarted = function(player, npc, triggerName)
    playDock(player, npc)
    player:endEvent()
end

return entity
