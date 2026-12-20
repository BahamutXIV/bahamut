-----------------------------------
-- NPC: Yayatoki_MasterPast_3
-- Quest behavior is owned by Quest interaction sections.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Yayatoki_MasterPast_3') then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
