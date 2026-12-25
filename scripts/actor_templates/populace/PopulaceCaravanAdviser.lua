-----------------------------------
-- Template: Populace Caravan Adviser
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    -- One bunch. CALIBRATION from era wiki evidence.
    local gysahlPrice = 2250
    local choice = callClientFunction(player, 'adviserAsk')

    -- A nil result already closed the talk turn. adviserBuyNG is the text-free close.
    if choice == 1 then
        callClientFunction(player, 'adviserAdvise')
    elseif choice == 2 then
        local purchaseChoice = callClientFunction(player, 'adviserSales', gysahlPrice)

        local bought = purchaseChoice == 1 and bahamut.shop.purchaseItem(player, bahamut.inventoryLocation.NORMAL,
            bahamut.item.GYSAHL_GREENS, 1, 1, gysahlPrice, bahamut.item.GIL)

        if bought then
            callClientFunction(player, 'adviserBuy')
        elseif purchaseChoice ~= nil then
            callClientFunction(player, 'adviserBuyNG')
        end
    elseif choice ~= nil then
        callClientFunction(player, 'adviserBuyNG')
    end

    player:endEvent()
end

return entity
