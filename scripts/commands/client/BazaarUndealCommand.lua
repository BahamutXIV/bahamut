-----------------------------------
-- Command: Bazaar Undeal
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- [CL] Operands: (listed item, nil, mode, nil, Bazaar actor, item stack,
-- attached count). The listed item returns to the Normal package.
function commandObject.onEventStarted(player, actor, triggerName, rewardItem, seekItem, bazaarType, arg1, bazaarActor)
    local result = nil
    if bazaarType == 30 then
        result = player:undealBazaarRepairItem()
    elseif type(rewardItem) == 'table' then
        result = player:undealBazaarItem(rewardItem)
    end

    if type(result) ~= 'table' or not result.applied then
        player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.TRANSACTION_FAILED, bahamut.messageType.SYSTEM)
    end

    player:endEvent()
end

return commandObject
