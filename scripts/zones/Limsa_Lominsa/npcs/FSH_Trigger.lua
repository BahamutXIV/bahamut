-----------------------------------
-- NPC: FSH_Trigger
-- Quest behavior is owned by Quest interaction sections.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'FSH_Trigger', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'FSH_Trigger') then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
