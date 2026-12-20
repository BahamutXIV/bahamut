-----------------------------------
-- NPC: Dariustel
-- Actor Class ID: 1001467
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    player:endEvent()
end

return entity
