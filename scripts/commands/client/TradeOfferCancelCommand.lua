-----------------------------------
-- Command: Trade Offer Cancel
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, commandId, result)
    getWorldManager():requestWorldTradeCancel(player)
    player:endEvent()
end

return commandObject
