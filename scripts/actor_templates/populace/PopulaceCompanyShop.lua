-----------------------------------
-- Template: Populace Company Shop
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onSpawn = function(player, npc)
    if bahamut and bahamut.questDispatch then
        bahamut.questDispatch.applySpawnGraphic(
            player, npc, npc.actorName, false)
    end
end

local gcOfficer =
{
    [bahamut.enpcClass.STORM_SERGEANT_GRIZZLY_GNAT] = bahamut.grandCompany.MAELSTROM,
    [bahamut.enpcClass.SERPENT_SERGEANT_HAURTELLE] = bahamut.grandCompany.TWIN_ADDER,
    [bahamut.enpcClass.FLAME_SERGEANT_RAHZ] = bahamut.grandCompany.IMMORTAL_FLAMES,
}


-- The client disables issuance rows while the whistle is held and bardings while
-- it is not: xivl-client-scripts:docs/npc-shop-transaction-contract.md.
local whistleForbidden =
{
    [bahamut.item.STORM_CHOCOBO_ISSUANCE] = true,
    [bahamut.item.SERPENT_CHOCOBO_ISSUANCE] = true,
    [bahamut.item.FLAME_CHOCOBO_ISSUANCE] = true,
}

local whistleRequired =
{
    [bahamut.item.LOMINSAN_HALF_BARDING] = true,
    [bahamut.item.LOMINSAN_BARDING] = true,
    [bahamut.item.LOMINSAN_CRESTED_BARDING] = true,
    [bahamut.item.GRIDANIAN_HALF_BARDING] = true,
    [bahamut.item.GRIDANIAN_BARDING] = true,
    [bahamut.item.GRIDANIAN_CRESTED_BARDING] = true,
    [bahamut.item.ULDAHN_HALF_BARDING] = true,
    [bahamut.item.ULDAHN_BARDING] = true,
    [bahamut.item.ULDAHN_CRESTED_BARDING] = true,
}

local function whistleAdmits(player, itemId)
    if not whistleForbidden[itemId] and not whistleRequired[itemId] then
        return true
    end

    local held = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):hasItem(bahamut.item.CHOCOBO_WHISTLE)

    return held == (whistleRequired[itemId] == true)
end

-- Returns the returned row and seal currency only when the player's current
-- company, rank and event context, and the officer's current source, all admit
-- it. Nothing read before a yield is reused here.
local function currentGcShopRow(player, npc, shopRowId)
    local company = player.gcCurrent
    if company == nil or company ~= gcOfficer[npc:getActorClassId()] then
        return nil
    end

    local entry = getGcSealShopItem(shopRowId)
    if entry == nil or entry.companyId ~= company then
        return nil
    end

    local ranks = { player.gcRankLimsa, player.gcRankGridania, player.gcRankUldah }
    if entry.rankRequirement > (ranks[company] or 0) then
        return nil
    end

    if not bahamut.shop.eventStockOpen(entry.eventFlagRequirement, player:getSpecialEventWork()) then
        return nil
    end

    if not whistleAdmits(player, entry.itemId) then
        return nil
    end

    local currency = bahamut.grandCompany.sealItem[company]
    if currency == nil then
        return nil
    end

    return entry, currency
end

entity.onEventStarted = function(player, npc, triggerName)
    if bahamut.questDispatch
        and bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    local npcId = npc:getActorClassId()

    if player.gcCurrent == gcOfficer[npcId] then
        callClientFunction(player, 'eventTalkPreJoin')
        while true do
            local eventTalkChoice = callClientFunction(player, 'eventTalkMainMenu', 8, 11)

            if eventTalkChoice == 1 then
                local t1, t2, t3 = callClientFunction(player, 'eventShopMenuOpen')


                while true do
                    local buyResult, buyIndex = callClientFunction(player, 'eventShopMenuAsk')
                    local location = bahamut.inventoryLocation.NORMAL

                    local entry = nil
                    local currency = nil
                    if buyIndex == -1 then
                        callClientFunction(player, 'eventShopMenuClose')
                        break
                    else
                        -- Prevent server crash from someone trying to buy a non-existent item via packet injection.
                        entry, currency = currentGcShopRow(player, npc, buyIndex)
                        if entry == nil then
                            callClientFunction(player, 'eventShopMenuClose')
                            break
                        end

                        if entry.itemCategory == 4 then
                            location = bahamut.inventoryLocation.KEYITEMS
                        end
                    end

                    bahamut.shop.purchaseItem(player, location, entry.itemId, entry.itemQuantity, entry.itemQuality, entry.sealCost, currency)
                end
            elseif eventTalkChoice == -1 then
                break
            end
        end
    else
        callClientFunction(player, 'eventTalkStepCantUse')
    end

    callClientFunction(player, 'eventTalkStepBreak')
    player:endEvent()
end

return entity
