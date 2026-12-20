-----------------------------------
-- Command: Item Move Package
-- Takes items out of the Loot package (4) into the bag. The client's
-- Get All sends no item reference and takes every slot.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

local obtainText = 25047      -- "You obtain <qty> <item>." (quantity, item, quality)
local cannotCarryText = bahamut.gameMessage.M25_CANNOT_CARRY_ANY_MORE_ITEMS

local function takeLoot(player, loot, item)
    local bag = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    if bag:addItem(item.itemId, item.quantity, item.quality) ~= 0 then
        player:sendGameMessage(getWorldMaster(), cannotCarryText, bahamut.messageType.SYSTEM)
        return false
    end

    -- The remover defaults to one unit; the bag just took the whole stack.
    loot:removeItemAtSlot(item.slot, item.quantity)
    player:sendGameMessage(getWorldMaster(), obtainText, bahamut.messageType.SYSTEM, item.quantity, item.itemId, item.quality)
    return true
end

function commandObject.onEventStarted(player, actor, triggerName, itemReference, targetPackage, sourcePackage, arg1, arg2, unknown, arg3, arg4, arg5, type9ItemIds)
    local loot = player:getItemPackage(bahamut.inventoryLocation.LOOT)
    if itemReference ~= nil and itemReference.itemPackage ~= nil then
        if bahamut.lootPackage.resolve(itemReference.itemPackage) == bahamut.inventoryLocation.LOOT then
            local item = loot:getItemAtSlot(itemReference.slot)
            if item ~= nil then
                takeLoot(player, loot, item)
            end
        end
    elseif sourcePackage == nil or bahamut.lootPackage.resolve(sourcePackage) == bahamut.inventoryLocation.LOOT then
        -- Slots are read before any removal; take from the end so earlier slots keep their place.
        local items = {}
        for slot = 0, loot.capacity - 1 do
            local item = loot:getItemAtSlot(slot)
            if item ~= nil then items[#items + 1] = item end
        end

        for i = #items, 1, -1 do
            if not takeLoot(player, loot, items[i]) then break end
        end
    end

    player:endEvent()
end

return commandObject
