-----------------------------------
-- Template: Populace Guild Shop
-----------------------------------

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

local guildShopInfo =
{ -- [actor id] = { saySheetId, guildmarkCurrency }
    [bahamut.enpcClass.SRAEMHA] = { 9, bahamut.item.MARAUDERS_GUILD_MARK },
    [bahamut.enpcClass.NOLINE] = { 24, bahamut.item.CULINARIANS_GUILD_MARK },
    [bahamut.enpcClass.QHAS_CHALAHKO] = { 18, bahamut.item.BLACKSMITHS_GUILD_MARK },
    [bahamut.enpcClass.FAUCILLIEN] = { 16, bahamut.item.FISHERMENS_GUILD_MARK },
    [bahamut.enpcClass.GALLIA] = { 21, bahamut.item.LEATHERWORKERS_GUILD_MARK },
    [bahamut.enpcClass.HETZKIN] = { 13, bahamut.item.CONJURERS_GUILD_MARK },
    [bahamut.enpcClass.KIPOPO] = { 15, bahamut.item.BOTANISTS_GUILD_MARK },
    [bahamut.enpcClass.CLAREMBALD] = { 11, bahamut.item.LANCERS_GUILD_MARK },
    [bahamut.enpcClass.CASSANDRA] = { 10, bahamut.item.ARCHERS_GUILD_MARK },
    [bahamut.enpcClass.FRANCES] = { 17, bahamut.item.CARPENTERS_GUILD_MARK },
    [bahamut.enpcClass.COYNACH] = { 8, bahamut.item.GLADIATORS_GUILD_MARK },
    [bahamut.enpcClass.MORUITH] = { 7, bahamut.item.PUGILISTS_GUILD_MARK },
    [bahamut.enpcClass.NYUNOEYA] = { 12, bahamut.item.THAUMATURGES_GUILD_MARK },
    [bahamut.enpcClass.KYLENE] = { 23, bahamut.item.ALCHEMISTS_GUILD_MARK },
    [bahamut.enpcClass.HNAUFRID] = { 20, bahamut.item.GOLDSMITHS_GUILD_MARK },
    [bahamut.enpcClass.LAFLA_MORFLA] = { 22, bahamut.item.WEAVERS_GUILD_MARK },
    [bahamut.enpcClass.SHILGEN] = { 14, bahamut.item.MINERS_GUILD_MARK },
    [bahamut.enpcClass.NOTRELCHAMPS] = { 19, bahamut.item.ARMORERS_GUILD_MARK },
}



entity.onSpawn = function(player, npc)
    if bahamut and bahamut.questDispatch then
        bahamut.questDispatch.applySpawnGraphic(
            player, npc, npc.actorName, false)
    end
end



entity.onEventStarted = function(player, npc)
    -- A quest line on a guild shop actor owns the talk, so it is answered
    -- before the shop menu takes the event and never returns.
    if bahamut and bahamut.questDispatch
        and bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    local npcId = npc:getActorClassId()
    local saySheetId = guildShopInfo[npcId][1]
    local shopCurrency = guildShopInfo[npcId][2]
    local shopPack = 0

    callClientFunction(player, 'welcomeTalk', nil, saySheetId, player)

    while true do
        local choice = callClientFunction(player, 'selectMode', nil, npcId, true, shopCurrency, 100)

        if choice == 101 then
            -- INFERRED binding of 101. Ten zeros make the client say there is nothing to refund.
            -- xivl-client-scripts:docs/npc-shop-transaction-contract.md
            callClientFunction(player, 'cashbackTalkCommand', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
        elseif choice == 3 then -- Undo Point Allotment
            player:resetBonusPointAllocation()
        elseif choice == 4 then -- Leave menu selected
            player:endEvent()
            break
        elseif choice == nil then -- Escape key hit to leave menu
            player:endEvent()
            break
        elseif choice >= 102 and choice <= 120 then -- Exchange marks for Materia
            shopPack = choice + 18                  -- Index offset
            if choice == 119 then
                shopPack = shopPack + 1
            elseif choice == 120 then -- Exchange marks for Crystals
                shopPack = 144
            end

            entity.processGuildShop(player, shopPack, shopCurrency)
        elseif choice == 121 then -- Exchange marks for Gil.  1 mark = 4 gil
            local markAmount = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):getItemCount(shopCurrency)
            bahamut.shop.purchaseItem(player, bahamut.inventoryLocation.CURRENCY, bahamut.item.GIL, markAmount * 4, 1, markAmount, shopCurrency)
        end
    end

    player:endEvent()
end



entity.processGuildShop = function(player, choice, currency)
    callClientFunction(player, 'openShopBuy', player, choice, currency)

    while true do
        local buyResult, quantity = callClientFunction(player, 'selectShopBuy', player)

        if buyResult == 0 or buyResult == nil then
            break
        end

        if type(buyResult) ~= 'number' or buyResult % 1 ~= 0 or buyResult < 1 or
            buyResult > 4294967295 or type(quantity) ~= 'number' or
            quantity % 1 ~= 0 or quantity < 1 or quantity > 4294967295 then
            break
        end

        -- ShopBuyWidget.getAskResult returns a one-based index and buy count.
        -- xivl-client-scripts:docs/gil-shop-widget-opening.md, selection boundary.
        local entry = getShopItem(choice * 1000 + buyResult)
        if entry == nil or entry.shopId ~= choice or entry.price < 0 or
            entry.price * quantity > 4294967295 then
            break
        end

        local location = choice == 144 and bahamut.inventoryLocation.CURRENCY or
            bahamut.inventoryLocation.NORMAL
        bahamut.shop.purchaseItem(player, location, entry.itemId, quantity,
            entry.itemQuality, entry.price * quantity, currency)
    end

    callClientFunction(player, 'closeShopBuy', player)
end

return entity
