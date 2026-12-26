-----------------------------------
-- Command: Dice
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, maxNumber)
    if maxNumber == nil or maxNumber > 1000 or maxNumber < 1 then
        maxNumber = 100
    end

    local result = math.random(0, maxNumber)

    local worldMaster = getWorldMaster()
    player:sendGameMessage(player, worldMaster, bahamut.gameMessage.DICE_ROLL, bahamut.messageType.SYSTEM, result, maxNumber)
    player:broadcastGameMessage(player, worldMaster, bahamut.gameMessage.DICE_ROLL, bahamut.messageType.SYSTEM, result, maxNumber)

    player:endEvent()
end

function commandObject.onEventUpdate(player, npc)
end

return commandObject
