-----------------------------------
-- Template: Populace Bounty Presenter
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    callClientFunction(player, 'eventLowerLevel', player)
    player:endEvent()
end

return entity
