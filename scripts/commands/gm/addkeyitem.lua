-----------------------------------
-- func: addkeyitem <key item id or name>
-- desc: Adds a key item to the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'q',
}

local fail             = bahamut.gmCommands.usageReporter('addkeyitem', '<key item id or name>')

function commandObject.onTrigger(player, q)
    local item, candidates = bahamut.itemLookup.resolveInCategory(q, 'Important/')
    if item == nil then
        local message = 'A key item id or name is required.'
        if candidates ~= nil then
            message = string.format('Ambiguous key item "%s". Candidate key item IDs: %s.',
                tostring(q), table.concat(candidates, ', '))
        elseif q ~= nil then
            message = string.format('Unknown key item "%s".', tostring(q))
        end

        fail(player, message)
        return
    end

    local label  = bahamut.gmCommands.itemLabel(item)
    local result = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):addItem(item.itemId, 1, 1)
    if result == 0 then
        bahamut.gmCommands.info(player, 'addkeyitem', string.format('Added key item %s.', label))
    else
        bahamut.gmCommands.error(player, 'addkeyitem', string.format('The key item %s could not be added.', label))
    end
end

return commandObject
