-----------------------------------
-- Template: Book Shelf
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    callClientFunction(player, 'bookTalk')
    player:endEvent()
end

return entity
