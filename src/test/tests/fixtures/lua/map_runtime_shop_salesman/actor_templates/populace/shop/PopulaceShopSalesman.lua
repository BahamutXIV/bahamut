local shopInfo =
{
    [1000458] = { 2027101, 101, 0, 5001 },
}

local shopRange =
{
    [5001] = { 2027101, 2027110 },
}


local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

-- Match the production purchase contract.
entity.openShopMenu = function(player, menuId, shopPack, itemRangeStart, itemRangeEnd, shopCurrency)
    callClientFunction(player, 'openShopBuy', player, shopPack, shopCurrency)

    while true do
        local buyResult, quantity = callClientFunction(player, 'selectShopBuy', player)

        if buyResult == 0 or buyResult == nil then
            callClientFunction(player, 'closeShopBuy', player)
            break
        end

        if itemRangeStart and itemRangeEnd then
            local itemChosen = (itemRangeStart - 1) + buyResult

            if itemChosen < itemRangeStart or itemChosen > itemRangeEnd then
                -- Reject an injected out-of-range selection.
                player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', '[ERROR] Client selected item exceeds the valid range.')
                callClientFunction(player, 'finishTalkTurn', player)
                player:endEvent()
                return
            end

            -- getShopItem resolves the client's shop-item slot id to the real item and
            -- its retail buy price (not item gamedata's sell price).
            local buyCount = quantity or 1
            local entry = getShopItem(itemChosen)
            if entry ~= nil then
                -- buyCount is client-controlled; reject non-integer, non-positive, or
                -- overflowing values before any inventory or currency operation. The
                -- and-chain must validate the type before any arithmetic.
                if not (type(buyCount) == 'number' and buyCount % 1 == 0 and buyCount >= 1 and entry.price * buyCount <= 4294967295) then
                    player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', '[ERROR] Client selected an invalid purchase quantity.')
                    callClientFunction(player, 'finishTalkTurn', player)
                    player:endEvent()
                    return
                end

                bahamut.shop.purchaseItem(player, bahamut.inventoryLocation.NORMAL, entry.itemId, buyCount, entry.itemQuality, entry.price * buyCount, shopCurrency)
            end
        end
    end
end

entity.openSellMenu = function(player)
    -- Selling pays gil through a sell-local currency value.
    local shopCurrency = 1000001
    callClientFunction(player, 'openShopSell', player)

    local itemId = 0
    local itemQuality = 1
    local itemPrice = 0

    while true do
        local sellResult, sellQuantity, sellState, unknown, sellItemSlot =
            callClientFunction(player, 'selectShopSell', player)

        if sellResult == nil then
            callClientFunction(player, 'closeShopSell', player)
            break
        elseif sellState == 1 then
            local itemToSell = player:getItemPackage(bahamut.inventoryLocation.NORMAL):getItemAtSlot(sellItemSlot - 1)
            if itemToSell == nil then
                -- Reject an empty client-selected slot.
                callClientFunction(player, 'finishTalkTurn', player)
                player:endEvent()
                return
            end

            itemId = itemToSell.itemId
            itemQuality = itemToSell.quality
            itemPrice = getItemData(itemId).sellPrice
            callClientFunction(player, 'informSellPrice', 1, sellItemSlot, itemPrice)
        elseif sellState == nil then
            bahamut.shop.sellItem(player, itemId, sellQuantity, itemQuality, itemPrice, sellItemSlot - 1, shopCurrency)
        end
    end
end

entity.onEventStarted = function(player, npc, triggerName)
    local npcId = npc:getActorClassId()

    if shopInfo[npcId] == nil then
        player:sendMessage(bahamut.messageType.SYSTEM, '', 'This PopulaceShopSalesman actor has no shop set.')
        player:endEvent()
        return
    end

    local shopCurrency = 1000001
    local welcomeText = 1
    local menuId = shopInfo[npcId][2]
    local shopCategory = shopInfo[npcId][3]

    local itemShop = 0
    local menuBuy = 1
    local menuBuyCount = 1
    local menuSell = 2
    local menuClose = -3

    local shopPack = shopInfo[npcId][4]
    local choice = nil

    callClientFunction(player, 'welcomeTalk', shopInfo[npcId][welcomeText], player)

    if shopCategory == itemShop then
        choice = callClientFunction(player, 'selectMode', menuId)
    end

    if choice and (choice >= menuBuy and choice <= menuBuyCount) then
        local chosenShopPackage = ((shopPack - 1) + choice)
        entity.openShopMenu(
            player,
            menuId,
            chosenShopPackage,
            shopRange[chosenShopPackage][1],
            shopRange[chosenShopPackage][2],
            shopCurrency)
    elseif choice == menuSell then
        entity.openSellMenu(player)
    end

    if choice == menuClose or choice == nil then
        callClientFunction(player, 'finishTalkTurn', player)
        player:endEvent()
        return
    end

    callClientFunction(player, 'finishTalkTurn', player)
    player:endEvent()
end

return entity
