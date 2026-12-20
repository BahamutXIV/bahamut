-----------------------------------
-- Template: Mining Point
-----------------------------------

local placeDriven = require('commands/client/PlaceDrivenCommand')
---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if triggerName == 'talkDefault' or triggerName == 'pushCommand' then
        if placeDriven.startAtPoint(player, npc) then
            return
        end
    end

    player:endEvent()
end

return entity
