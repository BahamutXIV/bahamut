-----------------------------------
-- func: delkeyitem <key item id or name>
-- desc: Removes a key item from the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'q',
}

local fail             = bahamut.gmCommands.usageReporter('delkeyitem', '<key item id or name>')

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

    local label   = bahamut.gmCommands.itemLabel(item)
    local package = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
    if not package:hasItem(item.itemId, 1) then
        bahamut.gmCommands.error(player, 'delkeyitem', string.format('You do not hold key item %s.', label))
        return
    end

    package:removeItem(item.itemId, 1)
    bahamut.gmCommands.info(player, 'delkeyitem', string.format('Requested removal of key item %s.', label))
end

return commandObject
