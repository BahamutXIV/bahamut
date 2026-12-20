-----------------------------------
-- NPC: Guencen
-- Actor Class ID: 1001468
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    player:endEvent()
end

return entity
