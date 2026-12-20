-----------------------------------
-- func: delitem <item id or name>
-- desc: Removes one item from the caller's inventory.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'q',
}

local fail             = bahamut.gmCommands.usageReporter('delitem', '<item id or name>')

function commandObject.onTrigger(player, q)
    local item, candidates = bahamut.itemLookup.resolveInCategory(q, 'Normal/')
    if item == nil then
        local message = 'An item id or name is required.'
        if candidates ~= nil then
            message = string.format('Ambiguous item "%s". Candidate Normal item IDs: %s.',
                tostring(q), table.concat(candidates, ', '))
        elseif q ~= nil then
            message = string.format('Unknown item "%s".', tostring(q))
        end

        fail(player, message)
        return
    end

    local label   = bahamut.gmCommands.itemLabel(item)
    local package = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    if not package:hasItem(item.itemId, 1) then
        bahamut.gmCommands.error(player, 'delitem', string.format('%s is not in your inventory.', label))
        return
    end

    package:removeItem(item.itemId, 1)
    bahamut.gmCommands.info(player, 'delitem', string.format('Requested removal of 1 x %s.', label))
end

return commandObject
