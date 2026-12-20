-----------------------------------
-- NPC: Nnmulika
-- Quest behavior is owned by Quest interaction sections.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Nnmulika', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Nnmulika') then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
