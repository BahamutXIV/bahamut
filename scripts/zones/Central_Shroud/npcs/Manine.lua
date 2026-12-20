-----------------------------------
-- NPC: Manine
-- Actor Class ID: 1500068
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    player:endEvent()
end

return entity
