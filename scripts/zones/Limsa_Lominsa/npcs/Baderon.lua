-----------------------------------
-- NPC: Baderon
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Baderon', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Baderon') then
        player:endEvent()
        return
    end

    bahamut.cityGuides.talk(player, 'Baderon')
    player:endEvent()
end

return entity
