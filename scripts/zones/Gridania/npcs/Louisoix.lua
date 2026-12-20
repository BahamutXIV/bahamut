-----------------------------------
-- NPC: Louisoix
-- Actor Class ID: 1060022
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    bahamut.npc.runDefaultTalk(player, npc:getZoneId(), npc.actorName)
    player:endEvent()
end

return entity
