-----------------------------------
-- NPC: Lorhzant
-- Actor Class ID: 1500005
-- Lower Decks dock exit. His small talk walks a passenger out of the docks.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.ferry.talk(player, npc, bahamut.ferry.leaveWithLorhzant)
end

return entity
