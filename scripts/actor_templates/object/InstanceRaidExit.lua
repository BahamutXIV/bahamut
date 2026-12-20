-----------------------------------
-- Template: Instance Raid Exit
-- The way out a primal raid leaves after a clear (globals/instance_raid.lua).
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if triggerName ~= 'talkDefault' then
        player:endEvent()
        return
    end

    bahamut.instanceRaid.useExit(player, npc)
end

return entity
