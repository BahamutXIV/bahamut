-----------------------------------
-- Template: Populace SNpc Standard
-- Selectable path companion interactions route through quest dispatch.
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onSpawn = function(player, npc)
    if bahamut and bahamut.questDispatch then
        bahamut.questDispatch.applySpawnGraphic(
            player, npc, npc.actorName, false)
    end
end

entity.onEventStarted = function(player, npc)
    if bahamut and bahamut.questDispatch
        and bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
