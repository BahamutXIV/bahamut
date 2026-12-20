function onEventStarted(player, actor, triggerName)
    callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandOpenTray')

    local tradeOffering = player:getTradeOfferings()

    while true do
        local widgetOpen, chosenOperation, tradeSlot, itemActor, quantity =
            callClientFunction(
                player,
                'delegateCommand',
                getStaticActor('TradeExecuteCommand'),
                'processUpdateTradeCommandTrayData',
                tradeOffering)

        if widgetOpen == false or widgetOpen == nil then
            getWorldManager():requestWorldTradeCancel(player)
            player:closeTradeTransaction()
            break
        end

        if not player:isTrading() or not player:getTradePartner():isTrading() then
            getWorldManager():requestWorldTradeCancel(player)
            player:closeTradeTransaction()
            break
        end

        if player:getTradePartner():isTradeAccepted() then
            callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandReply', 'targetfix')
        else
            callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandReply', 'reedit')
        end

        if player:isTradeAccepted() and player:getTradePartner():isTradeAccepted() then
            callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandCloseTray')
            getWorldManager():requestWorldTradeCancel(player)
            player:closeTradeTransaction()
            break
        elseif chosenOperation == 1 then
            player:removeTradeItem(tradeSlot - 1)
            callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandReply', 'set')
        elseif chosenOperation == 2 then
            player:clearTradeItems()
            callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandReply', 'set')
        elseif chosenOperation == 3 then
            player:addTradeItem(tradeSlot - 1, itemActor, quantity)
            callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandReply', 'set', 2, 2, 2, 2)
        elseif chosenOperation == 4 then
            player:addTradeItem(tradeSlot - 1, itemActor, quantity)
            callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandReply', 'set')
        elseif chosenOperation == 11 then
            getWorldManager():requestWorldTradeCancel(player)
            player:closeTradeTransaction()
            break
        elseif chosenOperation == 12 then
            callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandReply', 'fix')
            player:acceptTrade(true)
        elseif chosenOperation == 13 then
            callClientFunction(player, 'delegateCommand', getStaticActor('TradeExecuteCommand'), 'processTradeCommandReply', 'doedit')
            player:acceptTrade(false)
        end

        wait(1)
    end

    player:endEvent()
end
