-----------------------------------
-- Command: Bazaar Trade
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, rewardItem, seekItemOrCost, seekAmount, arg1, bazaarActorId, rewardAmount, rewardItemId, nameIndex, arg2, type9ItemIds)
    bazaarActorId = bahamut.eventActor.idOf(bazaarActorId)

    local result = nil
    if type(seekItemOrCost) == 'number' then
        result = player:prepareBazaarPurchase(rewardItem, seekItemOrCost, bazaarActorId, rewardAmount, rewardItemId)
    end

    if type(result) == 'table' and result.pending and not result.applied and player:isBazaarPurchaseReady() then
        result = player:completeBazaarPurchase(rewardItem, seekItemOrCost, bazaarActorId, rewardAmount, rewardItemId)
    end

    if type(result) == 'table' and result.applied then
        player:endEvent()
        return
    end

    local worldMaster = getWorldMaster()
    -- Stock late-input replay remains held at the native admission boundary.
    if type(result) == 'table' and result.error == 'insufficient_gil' then
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.INSUFFICIENT_GIL, bahamut.messageType.SYSTEM)
    else
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.TRANSACTION_FAILED, bahamut.messageType.SYSTEM)
    end

    player:endEvent()
end

return commandObject
