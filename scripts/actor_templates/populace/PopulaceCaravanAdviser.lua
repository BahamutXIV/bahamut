-----------------------------------
-- Template: Populace Caravan Adviser
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local gysahlPrice = 20
    local choice = callClientFunction(player, 'adviserAsk')

    if choice == 1 then
        callClientFunction(player, 'adviserAdvise')
    elseif choice == 2 then
        local purchaseChoice = callClientFunction(player, 'adviserSales', gysahlPrice)

        if purchaseChoice == 1 then
            callClientFunction(player, 'adviserBuy')
        elseif purchaseChoice == 2 then
            callClientFunction(player, 'adviserBuyNG')
        end
    elseif choice == 3 then
        callClientFunction(player, 'adviserDeffault')
    end

    player:endEvent()
end

return entity
