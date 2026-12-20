-----------------------------------
-- Command: Shot
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- This client class has no typed action implementation.
function commandObject.onEventStarted(player)
    player:sendMessage(bahamut.messageType.SYSTEM, '', 'That action is not implemented yet.')
    player:endEvent()
end

return commandObject
