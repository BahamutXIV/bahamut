-----------------------------------
-- NPC: Momodi
-- Actor Class ID: 1000841
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Momodi', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Momodi') then
        player:endEvent()
        return
    end

    bahamut.cityGuides.talk(player, 'Momodi')
    player:endEvent()
end

return entity
