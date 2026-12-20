-----------------------------------
-- NPC: Bodenolf
-- Quest behavior is owned by Quest interaction sections.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Bodenolf', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Bodenolf') then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
