-----------------------------------
-- NPC: Mizzenmast Bed
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Mizzenmast_Bed', false)
end

function entity.onEventStarted(player, npc)
    player:endEvent()
end

return entity
