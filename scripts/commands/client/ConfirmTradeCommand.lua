-----------------------------------
-- Command: Confirm Trade
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}


function commandObject.onEventStarted(player, actor, triggerName, groupType, result)
    if (groupType == 1 or groupType == 2) and result ~= nil and result >= 30000 and result <= 39999 then
        local actualResult = groupType
        groupType = result
        result = actualResult
    end

    -- Accept opens the trade widget. It does not fix the offer.
    local partner = player:getTradePartner()
    if result == 1 then
        -- The ask dialog and the trade widget share a client widget slot, so the
        -- dialog closes before the widget kick. Server calibration: one second.
        player:endEvent()
        wait(1)
        getWorldManager():requestWorldTradeAccept(player, partner)
        return
        -- Refuse tears down the pending relation.
    elseif result == 2 then
        getWorldManager():requestWorldTradeCancel(player)
    end

    player:endEvent()
end

return commandObject
