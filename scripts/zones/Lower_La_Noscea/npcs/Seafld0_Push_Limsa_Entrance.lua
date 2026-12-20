-----------------------------------
-- NPC: Seafld0_Push_Limsa_Entrance
-- Quest behavior is owned by Quest interaction sections.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Seafld0_Push_Limsa_Entrance', false)
    local active = bahamut.questDispatch.findActiveRoute(player, 'Seafld0_Push_Limsa_Entrance') ~= nil
    -- This radius-30 circle at the Limsa entrance is walked by every player
    -- leaving the city; only the Treasures of the Main escort section owns
    -- it, so it stays disarmed here for everyone else.
    player:setEventStatus(npc, 'pushDefault', active, active and 0x2 or 0x0)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Seafld0_Push_Limsa_Entrance') then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
