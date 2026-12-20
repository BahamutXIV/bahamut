-----------------------------------
-- Template: Populace Branchs Vendor
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    callClientFunction(player, 'eventTalkWelcome', player)
    callClientFunction(player, 'eventSearchItemAsk', nil, 0)
    callClientFunction(player, 'eventTalkStepBreak', player)
    player:endEvent()
end

return entity
