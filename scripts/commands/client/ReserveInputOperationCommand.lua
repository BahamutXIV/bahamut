-----------------------------------
-- Command: Priority Input
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- The client sends 0 for no word, 1 for off or 2 for on.
-- xivl-client-scripts:docs/text-command-clause-census.md#display-and-queue-operands
function commandObject.onEventStarted(player, actor, triggerName, operand)
    local choice = tonumber(operand)
    local textId = nil
    if choice == 0 then
        textId = player:isActionQueueEnabled() and
            bahamut.gameMessage.M25_PRIORITY_INPUT_ACTIONS_CURRENTLY_ENABLED or
            bahamut.gameMessage.M25_PRIORITY_INPUT_ACTIONS_CURRENTLY_DISABLED
    end

    -- A failed save drops the calls after it, so the event ends first.
    player:endEvent()

    if choice == 2 then
        player:setActionQueueEnabled(true)
        textId = bahamut.gameMessage.M25_PRIORITY_INPUT_ACTIONS_ENABLED
    elseif choice == 1 then
        player:setActionQueueEnabled(false)
        textId = bahamut.gameMessage.M25_PRIORITY_INPUT_ACTIONS_DISABLED
    end

    if textId ~= nil then
        player:sendGameMessage(getWorldMaster(), textId, bahamut.messageType.SYSTEM)
    end
end

return commandObject
