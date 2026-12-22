-----------------------------------
-- Command: Item Waste
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, itemReference, targetPackage, sourcePackage, arg1, arg2, unknown, arg3, arg4, arg5, type9ItemIds)
    local packageId = bahamut.lootPackage.resolve(itemReference.itemPackage)
    -- An omitted quantity defaults to one unit; Waste discards the whole selected stack.
    local itemPackage = player:getItemPackage(packageId)
    local item = itemPackage:getItemAtSlot(itemReference.slot)
    if item ~= nil then
        itemPackage:removeItemAtSlot(itemReference.slot, item.quantity)
    end

    player:endEvent()
end

return commandObject
