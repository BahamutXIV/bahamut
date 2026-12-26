-----------------------------------
-- Command: Trade Execute
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}


function commandObject.onEventStarted(player, actor, triggerName)
    local tradeCommand = getStaticActor('TradeExecuteCommand')
    callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandOpenTray')

    local tradeOffering = player:getTradeOfferings()
    local lastPartnerAccepted = false

    -- The client never pushes a widget operation, so each trader's coroutine polls.
    while true do
        local widgetOpen, chosenOperation, tradeSlot, itemActor, quantity, itemPackageId, itemSlot = callClientFunction(player, 'delegateCommand', tradeCommand,
            'processUpdateTradeCommandTrayData')

        if widgetOpen == false or widgetOpen == nil then
            player:acceptTrade(false)
            player:closeTradeTransaction()
            break
        end

        -- The partner's coroutine may have finished or canceled the trade first.
        if not player:isTrading() or not player:getTradePartner():isTrading() then
            callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandCloseTray')
            player:closeTradeTransaction()
            break
        end

        -- Cancellation wins even when both traders have fixed their offers.
        if chosenOperation == 11 then
            player:acceptTrade(false)
            callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandCloseTray')
            player:closeTradeTransaction()
            break
        end

        local partnerAccepted = player:getTradePartner():isTradeAccepted() == true

        if player:isTradeAccepted() and partnerAccepted then
            callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandCloseTray')
            player:closeTradeTransaction()
            break
        end

        -- Reply only when the partner's acceptance changes. A reply on every
        -- poll adds a client round trip to each widget input.
        if partnerAccepted ~= lastPartnerAccepted then
            if partnerAccepted then
                callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandReply', 'targetfix')
            else
                callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandReply', 'reedit')
            end

            lastPartnerAccepted = partnerAccepted
        end

        -- Remove one offered slot.
        if chosenOperation == 1 then
            player:removeTradeItem(tradeSlot - 1)
            callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandReply', 'set')
            -- Clear the whole offer.
        elseif chosenOperation == 2 then
            player:clearTradeItems()
            callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandReply', 'set')
            -- Offer an inventory item.
        elseif chosenOperation == 3 then
            if player:addTradeItem(tradeSlot - 1, itemActor, quantity) then
                callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandReply', 'set', 2, 2, 2, 2)
            else
                callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandReply', 'cantset')
            end

            -- Offer gil.
        elseif chosenOperation == 4 then
            local reply = player:addTradeItem(tradeSlot - 1, itemActor, quantity) and 'set' or 'cantset'
            callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandReply', reply)
            -- Fix this trader's offer.
        elseif chosenOperation == 12 then
            callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandReply', 'fix')
            player:acceptTrade(true)
            -- Return to editing.
        elseif chosenOperation == 13 then
            callClientFunction(player, 'delegateCommand', tradeCommand, 'processTradeCommandReply', 'doedit')
            player:acceptTrade(false)
        end

        -- Server calibration: poll interval.
        wait(0.1)
    end

    player:endEvent()
end

return commandObject
