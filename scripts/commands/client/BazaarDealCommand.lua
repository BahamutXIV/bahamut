-----------------------------------
-- Command: Bazaar Deal
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- [CL] Operands: (item in the seller's bag, 1000001, mode, nil, Bazaar actor,
-- chosen quantity, price). Only the player's own Bazaar is served here; the
-- native handler re-reads the event operands and refuses any that differ.
function commandObject.onEventStarted(player, actor, triggerName, rewardItem, seekItem, bazaarMode, arg1, bazaarActor, rewardAmount, seekAmount)
    local result = nil
    -- xivl-client-scripts:docs/repair-request-client-contract.md, reward-first kind 30.
    if bazaarMode == 30 then
        result = player:dealBazaarRepairItem()
    elseif type(rewardItem) == 'table' and type(bazaarMode) == 'number' and type(rewardAmount) == 'number' and type(seekAmount) == 'number' then
        result = player:dealBazaarItem(rewardItem, bazaarMode, rewardAmount, seekAmount)
    end

    if type(result) ~= 'table' or not result.applied then
        player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.TRANSACTION_FAILED, bahamut.messageType.SYSTEM)
    end

    player:endEvent()
end

return commandObject
