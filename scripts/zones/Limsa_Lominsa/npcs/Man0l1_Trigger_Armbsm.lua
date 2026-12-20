-----------------------------------
-- NPC: Man0l1_Trigger_Armbsm
-- Quest behavior is owned by Quest interaction sections.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Man0l1_Trigger_Armbsm', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Man0l1_Trigger_Armbsm') then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
