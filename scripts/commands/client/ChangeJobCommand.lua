-----------------------------------
-- Command: Change Job
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, caller, commandRequest, mode)
    player:changeJob(mode)
    player:endEvent()
end

return commandObject
