-----------------------------------
-- NPC: Man0l1_Bodenolf
-- Quest behavior is owned by Quest interaction sections.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Man0l1_Bodenolf', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Man0l1_Bodenolf') then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
