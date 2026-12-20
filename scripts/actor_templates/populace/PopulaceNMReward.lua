-----------------------------------
-- Template: Populace NM Reward
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    callClientFunction(player, 'eventTalkStep0', player, 0)

    player:endEvent()
end

return entity
