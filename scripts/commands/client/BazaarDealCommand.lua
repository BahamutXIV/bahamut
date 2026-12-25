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
        local message = bahamut.gameMessage.TRANSACTION_FAILED
        -- INFERRED: the server answers a damaged listing with this row.
        if type(result) == 'table' and result.error == 'damaged' then
            message = bahamut.gameMessage.M25_ITEMS_LESS_THAN_MINT_CONDITION_25115
        end

        player:sendGameMessage(player, getWorldMaster(), message, bahamut.messageType.SYSTEM)
    end

    player:endEvent()
end

return commandObject
