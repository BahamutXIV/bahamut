-----------------------------------
-- Template: Populace Black Marketeer
-----------------------------------

local shopInfo =
{ -- [ index ] = { itemId, gilPrice, sealPrice, city, itemCategory }
    [1001] = { bahamut.item.DUSKEN_DRAUGHT, 100, 10000, 1, 1 },
    [1002] = { bahamut.item.COMPANY_ISSUE_ENGINEERING_MANUAL, 400, 40000, 1, 1 },
    [1003] = { bahamut.item.COMPANY_ISSUE_SURVIVAL_MANUAL, 400, 40000, 1, 1 },
    [1004] = { bahamut.item.COMPANY_ISSUE_ENGINEERING_MANUAL_II, 1000, 100000, 1, 1 },
    [1005] = { bahamut.item.COMPANY_ISSUE_SURVIVAL_MANUAL_II, 1000, 100000, 1, 1 },
    [1101] = { bahamut.item.PATRIOTS_CHOKER, 1500, 150000, 1, 2 },
    [1102] = { bahamut.item.PATRIOTS_BRACELET, 2000, 200000, 1, 2 },
    [1301] = { bahamut.item.LOMINSAN_AETHERPASS, 4000, 400000, 1, 4 },
    [2001] = { bahamut.item.KISS_OF_THE_MORNING_MEADOW, 100, 10000, 2, 1 },
    [2002] = { bahamut.item.COMPANY_ISSUE_ENGINEERING_MANUAL, 400, 40000, 2, 1 },
    [2003] = { bahamut.item.COMPANY_ISSUE_SURVIVAL_MANUAL, 400, 40000, 2, 1 },
    [2004] = { bahamut.item.COMPANY_ISSUE_ENGINEERING_MANUAL_II, 1000, 100000, 2, 1 },
    [2005] = { bahamut.item.COMPANY_ISSUE_SURVIVAL_MANUAL_II, 1000, 100000, 2, 1 },
    [2101] = { bahamut.item.PATRIOTS_CHOKER, 1500, 150000, 2, 2 },
    [2102] = { bahamut.item.PATRIOTS_BRACELET, 2000, 200000, 2, 2 },
    [2301] = { bahamut.item.GRIDANIAN_AETHERPASS, 4000, 400000, 2, 4 },
    [3001] = { bahamut.item.ONYX_TEARS, 100, 10000, 3, 1 },
    [3002] = { bahamut.item.COMPANY_ISSUE_ENGINEERING_MANUAL, 400, 40000, 3, 1 },
    [3003] = { bahamut.item.COMPANY_ISSUE_SURVIVAL_MANUAL, 400, 40000, 3, 1 },
    [3004] = { bahamut.item.COMPANY_ISSUE_ENGINEERING_MANUAL_II, 1000, 100000, 3, 1 },
    [3005] = { bahamut.item.COMPANY_ISSUE_SURVIVAL_MANUAL_II, 1000, 100000, 3, 1 },
    [3101] = { bahamut.item.PATRIOTS_CHOKER, 1500, 150000, 3, 2 },
    [3102] = { bahamut.item.PATRIOTS_BRACELET, 2000, 200000, 3, 2 },
    [3301] = { bahamut.item.ULDAHN_AETHERPASS, 4000, 400000, 3, 4 },
}

local cityByActor =
{
    [bahamut.enpcClass.MOMOROON] = 1, -- Momoroon, Limsa Lominsa
    [bahamut.enpcClass.GAGAROON] = 2, -- Gagaroon, Gridania
    [bahamut.enpcClass.LALAROON] = 3, -- Lalaroon, Ul'dah
}


local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    -- CALIBRATION from era wiki evidence.
    local commemorativeCoinValue = 30000
    local playerGC = player.gcCurrent
    local playerGCSeal = bahamut.grandCompany.sealItem[playerGC]
    local npcCity = cityByActor[npc:getActorClassId()]

    callClientFunction(player, 'eventTalkWelcome', player)

    if player:getItemPackage(bahamut.inventoryLocation.NORMAL):hasItem(bahamut.item.COMMEMORATIVE_COIN) and playerGC > 0 then
        local coinChoice = callClientFunction(player, 'eventSellItemAsk', player, bahamut.item.COMMEMORATIVE_COIN, commemorativeCoinValue)
        if coinChoice == 1 then
            entity.processMainMenu(player, npcCity, playerGCSeal)
        elseif coinChoice == 2 then
            entity.tradeCoin(player, playerGC, commemorativeCoinValue)
        end
    else
        if playerGC == 0 then
            entity.processGilShop(player, npcCity)
        else
            entity.processMainMenu(player, npcCity, playerGCSeal)
        end
    end

    callClientFunction(player, 'eventTalkBye', player)
    callClientFunction(player, 'eventTalkStepBreak', player)
    player:endEvent()
end


-- The coin is kept unless every seal fits under the rank cap.
entity.tradeCoin = function(player, company, value)
    local seal = bahamut.grandCompany.sealItem[company]
    local status = bahamut.grandCompany.checkSeals(player, company, value)
    if status == bahamut.invError.FULL then
        player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.M25_CANNOT_CARRY_ANY_MORE_ITEMS,
            bahamut.messageType.SYSTEM)
    end

    if status ~= bahamut.invError.SUCCESS then
        return
    end

    status = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):addItem(seal, value, 1)
    if status ~= bahamut.invError.SUCCESS then
        return
    end

    player:getItemPackage(bahamut.inventoryLocation.NORMAL):removeItem(bahamut.item.COMMEMORATIVE_COIN, 1)
    player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.TRADE_ITEM, bahamut.messageType.SYSTEM,
        bahamut.item.COMMEMORATIVE_COIN, 1, seal, 1, 1, value)
end


entity.processMainMenu = function(player, npcCity, playerGCSeal)
    local currencyType = callClientFunction(player, 'eventAskMainMenu', player)
    if currencyType == 1 then
        entity.processGilShop(player, npcCity)
    elseif currencyType == 2 then
        entity.processSealShop(player, npcCity, playerGCSeal)
    end
end


entity.processGilShop = function(player, npcCity)
    callClientFunction(player, 'eventGilShopMenuOpen', player)

    while true do
        local _, buyResult = callClientFunction(player, 'eventGilShopMenuAsk', player)
        local row = shopInfo[buyResult]

        -- A cancel, an unknown row and another city's row all close the widget.
        if row == nil or row[4] ~= npcCity then
            callClientFunction(player, 'eventGilShopMenuClose', player)
            break
        end

        local location = bahamut.inventoryLocation.NORMAL
        if row[5] == 4 then
            location = bahamut.inventoryLocation.KEYITEMS
        end

        bahamut.shop.purchaseItem(player, location, row[1], 1, 1, row[2], bahamut.item.GIL)
    end
end


entity.processSealShop = function(player, npcCity, playerGCSeal)
    callClientFunction(player, 'eventSealShopMenuOpen', player)

    while true do
        local _, buyResult = callClientFunction(player, 'eventSealShopMenuAsk', player)
        local row = shopInfo[buyResult]

        -- A cancel, an unknown row and another city's row all close the widget.
        if row == nil or row[4] ~= npcCity then
            callClientFunction(player, 'eventSealShopMenuClose', player)
            break
        end

        local location = bahamut.inventoryLocation.NORMAL
        if row[5] == 4 then
            location = bahamut.inventoryLocation.KEYITEMS
        end

        bahamut.shop.purchaseItem(player, location, row[1], 1, 1, row[3], playerGCSeal)
    end
end

return entity
