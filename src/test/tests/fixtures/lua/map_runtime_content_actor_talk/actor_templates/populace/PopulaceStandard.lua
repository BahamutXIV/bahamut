-----------------------------------
-- Fixture: Populace Standard
-- Records the class id the engine handed the hook, so the talk route for a
-- contentArea:spawnActor roster actor is observable without the shipped
-- template's quest dispatch.
-----------------------------------

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc)
    player:setCharVar('ContentTalkClass', npc:getActorClassId())
    player:endEvent()
end

return entity
