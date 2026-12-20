-----------------------------------
-- Devide Attack Weapon Skill Command
-- Devide is the retail class-path spelling of Divide; the name binds the
-- client actor class and never renames.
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

    player:sendMessage(bahamut.messageType.SYSTEM, '', 'That action is not implemented yet.')
    player:endEvent()
end

return commandObject
