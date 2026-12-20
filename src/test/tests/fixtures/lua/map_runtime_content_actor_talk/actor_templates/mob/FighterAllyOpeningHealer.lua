-----------------------------------
-- Fixture: Fighter Ally Opening Healer
-- Records the class id the engine handed the hook, so the content-actor talk
-- route is observable without the shipped template's quest dispatch.
-----------------------------------

local entity = {}

entity.init = function(npc)
    return true, true, 10, 0, 1, true, false, false, false, false, false, false, false, 0
end

entity.onEventStarted = function(player, npc)
    player:setCharVar('ContentTalkClass', npc:getActorClassId())
    player:endEvent()
end

return entity
