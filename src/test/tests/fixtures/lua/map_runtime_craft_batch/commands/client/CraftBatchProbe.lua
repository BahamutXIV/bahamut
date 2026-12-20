local commandObject = {}

function commandObject.onEventStarted(player)
    local package = player:getItemPackage(0)
    local source = package:getItemAtSlot(0)
    local applied, errorCode = player:applyInventoryOperations(
        {
            {
                kind = 'removeItem',
                packageId = 0,
                itemId = 5001,
                quantity = 1,
                quality = 1,
            },
            {
                kind = 'removeItemAtSlot',
                packageId = 0,
                itemId = source.itemId,
                quantity = 1,
                slot = source.slot,
                serverItemId = source.serverItemId,
            },
            {
                kind = 'addItem',
                packageId = 0,
                itemId = 6002,
                quantity = 1,
                quality = source.quality,
                sourceItem =
                {
                    packageId = 0,
                    itemId = source.itemId,
                    slot = source.slot,
                    serverItemId = source.serverItemId,
                },
            },
        })
    assert(applied == true, 'craft batch failed: ' .. tostring(errorCode))
    player:endEvent()
end

return commandObject
