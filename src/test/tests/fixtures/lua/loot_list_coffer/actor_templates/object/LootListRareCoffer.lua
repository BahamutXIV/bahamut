-----------------------------------
-- Fixture: Loot List Rare Coffer
-- Releases a Rare catalog item and a normal one the way a clear coffer does, so the native
-- loot-list producer runs without the shipped raid state.
-----------------------------------

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if triggerName == 'talkDefault' then
        player:releaseCofferLoot({ 4030013, 1000004 })
    end

    player:endEvent()
end

return entity
