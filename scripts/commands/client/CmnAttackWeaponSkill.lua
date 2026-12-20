-----------------------------------
-- Common Attack Weapon Skill Command
-- Registered battle actions execute through their typed native owner.
-- This client-class fallback closes unsupported requests.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player)
    if player:getState() ~= bahamut.actorState.ACTIVE then
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.ACTIVE_MODE_ONLY, bahamut.messageType.SYSTEM)
        player:endEvent()
        return
    end

    player:sendMessage(bahamut.messageType.SYSTEM, '', 'That weaponskill is not implemented yet.')
    player:endEvent()
end

return commandObject
