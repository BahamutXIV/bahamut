-----------------------------------
-- Point Search Ability Command
-- Registered battle actions execute through their typed native owner.
-- This client-class fallback closes unsupported requests.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player)
    player:sendMessage(bahamut.messageType.SYSTEM, '', 'That action is not implemented yet.')
    player:endEvent()
end

return commandObject
