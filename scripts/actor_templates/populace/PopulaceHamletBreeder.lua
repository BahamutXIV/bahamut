-----------------------------------
-- Template: Populace Hamlet Breeder
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    callClientFunction(player, 'defTalk', player)

    player:endEvent()
end

return entity
