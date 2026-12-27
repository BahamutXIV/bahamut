-----------------------------------
-- Self Repair
-- Text rows for a bag repair the server refuses.
-----------------------------------

bahamut = bahamut or {}
bahamut.crafting = bahamut.crafting or {}

-- Returns the refusal row, or nil when the item may go to repairItemAtSlot.
-- xivl-client-scripts:docs/item-repair-eligibility-contract.md
function bahamut.crafting.selfRepairRefusal(player, item, itemData)
    if itemData == nil or itemData.isRepairable ~= true then
        return bahamut.gameMessage.M40_ITEM_CANNOT_REPAIRED
    end

    local repairSkill = itemData.repairSkill or 0
    if repairSkill > 0 then
        -- The stock client disables the button for a wrong class. Row by its text.
        if player:getClass() ~= repairSkill then
            return bahamut.gameMessage.M40_HAVE_CLASS_REQUIRED_REPAIR_ITEM
        end

        if player:getClassLevel(repairSkill) < itemData.repairLevel then
            return bahamut.gameMessage.M40_MEET_REQUIRED_CONDITIONS
        end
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
