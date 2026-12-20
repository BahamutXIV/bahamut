-----------------------------------
-- Template: Instance Raid Treasure Box
-- The coffer a primal raid leaves after a clear (globals/instance_raid.lua).
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if triggerName == 'talkDefault' then
        bahamut.instanceRaid.openCoffer(player, npc)
    end

    player:endEvent()
end

return entity
