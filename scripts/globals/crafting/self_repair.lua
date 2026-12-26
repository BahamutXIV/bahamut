-----------------------------------
-- Self Repair
-- Text rows for a bag repair the server refuses.
-----------------------------------

bahamut = bahamut or {}
bahamut.crafting = bahamut.crafting or {}

-- Returns the refusal row, or nil when the item may go to repairItemAtSlot.
-- That call still refuses a wrong class or a low level without text.
-- xivl-client-scripts:docs/item-repair-eligibility-contract.md
function bahamut.crafting.selfRepairRefusal(player, item, itemData)
    if itemData == nil or itemData.isRepairable ~= true then
        return bahamut.gameMessage.M40_ITEM_CANNOT_REPAIRED
    end

    if (item.durability or 0) >= itemData.durability then
        return bahamut.gameMessage.M40_ITEM_NEED_REPAIRS
    end

    local materials = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    if materials == nil or
        materials:getItemCount(itemData.repairItem, 1) < itemData.repairItemQuantity then
        return bahamut.gameMessage.M40_HAVE_NECESSARY_REPAIR_MATERIALS_40241
    end

    return nil
end
