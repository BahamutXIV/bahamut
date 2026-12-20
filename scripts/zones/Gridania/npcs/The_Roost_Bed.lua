-----------------------------------
-- NPC: The Roost Bed
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'The_Roost_Bed', false)
end

function entity.onEventStarted(player, npc)
    player:endEvent()
end

return entity
