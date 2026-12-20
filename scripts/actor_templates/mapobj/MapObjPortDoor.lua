-----------------------------------
-- Template: Map Object Port Door
-- Ferry dock and deck gates: the entry gate registers for the next sailing,
-- the exit gate leaves the dock or the ship.
-----------------------------------

local ENTRY_DOOR = 5900010
local EXIT_DOOR = 5900012

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local actorClassId = npc:getActorClassId()
    if actorClassId == ENTRY_DOOR then
        bahamut.ferry.enterDock(player, npc)
    elseif actorClassId == EXIT_DOOR then
        bahamut.ferry.leaveDock(player, npc)
    else
        player:endEvent()
    end
end

return entity
