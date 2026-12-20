-----------------------------------
-- Command: Equip
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, equippedItem, param1, param2, param3, param4, param5, param6, param7, equipSlot, itemDBIds)
    player:changeEquipment(
        equipSlot - 1,
        equippedItem and equippedItem.itemPackage,
        equippedItem and equippedItem.slot)
    player:endEvent()
end

return commandObject
