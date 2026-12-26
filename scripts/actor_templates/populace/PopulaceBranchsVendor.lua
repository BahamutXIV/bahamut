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
    -- The map answers item search requests only in the zone that opened the search.
    player:setLocalVar('itemSearchZone', player:getZoneId())
    callClientFunction(player, 'eventSearchItemAsk', nil, 0)
    callClientFunction(player, 'eventTalkStepBreak', player)
    player:endEvent()
end

return entity
