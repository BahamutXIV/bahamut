-----------------------------------
-- Command: Party Resign
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName)
    getWorldManager():requestWorldPartyLeave(player)
    player:endEvent()
end

return commandObject
