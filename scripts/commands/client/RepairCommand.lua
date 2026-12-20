-----------------------------------
-- Command: Repair
-- The client's Repair command on an item (ready command 22013).
-- The item reference is re-resolved
-- and fully validated in C++, so a stale client slot cannot repair another
-- item. Materials resolve server-side from the normal package.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, itemReference, ...)
    if type(itemReference) ~= 'table'
        or itemReference.itemPackage == nil or itemReference.slot == nil then
        for _, value in ipairs({ ... }) do
            if type(value) == 'table'
                and value.itemPackage ~= nil and value.slot ~= nil then
                itemReference = value
                break
            end
        end
    end

    if type(itemReference) ~= 'table'
        or itemReference.itemPackage == nil or itemReference.slot == nil then
        player:endEvent()
        return
    end

    local package = player:getItemPackage(itemReference.itemPackage)
    if package == nil then
        player:endEvent()
        return
    end

    local stack = package:getItemAtSlot(itemReference.slot)
    if type(stack) ~= 'table' or stack.itemId == nil then
        player:endEvent()
        return
    end

    local itemData = getItemData(stack.itemId)
    if itemData == nil or itemData.isRepairable ~= true then
        player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '[Repair] ',
            'That item cannot be repaired.')
        player:endEvent()
        return
    end

    package:repairItemAtSlot(itemReference.slot)
    player:endEvent()
end

return commandObject
