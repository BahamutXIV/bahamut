-----------------------------------
-- func: additem <item id or name> [quantity] [quality]
-- desc: Adds an item to the caller's inventory.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'qss',
}

local fail             = bahamut.gmCommands.usageReporter('additem', '<item id or name> [quantity] [quality]')

function commandObject.onTrigger(player, itemArg, quantityArg, qualityArg)
    local item, candidates = bahamut.itemLookup.resolveInCategory(itemArg, 'Normal/')
    if item == nil then
        local message = 'An item id or name is required.'
        if candidates ~= nil then
            message = string.format('Ambiguous item "%s". Candidate Normal item IDs: %s.',
                tostring(itemArg), table.concat(candidates, ', '))
        elseif itemArg ~= nil then
            message = string.format('Unknown item "%s".', tostring(itemArg))
        end

        fail(player, message)
        return
    end

    -- The client's name sheet holds the literal placeholder "[en]" for rows it never named.
    if item.name == '[en]' then
        fail(player, string.format('Item %d has no client name and cannot be added.', item.itemId))
        return
    end

    local quantity = quantityArg == nil and 1 or tonumber(quantityArg)
    local quality  = qualityArg == nil and 1 or tonumber(qualityArg)

    if quantity == nil or quantity < 1 or quantity > item.maxStack
        or quantity ~= math.floor(quantity) then
        fail(player, string.format('Quantity must be a whole number from 1 to %d%s.',
            item.maxStack, bahamut.gmCommands.got(quantityArg)))
        return
    end

    if quality == nil or quality < 0 or quality > 255 or quality ~= math.floor(quality) then
        fail(player, 'Quality must be a whole number from 0 to 255' .. bahamut.gmCommands.got(qualityArg) .. '.')
        return
    end

    local label  = bahamut.gmCommands.itemLabel(item)
    local result = player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(item.itemId, quantity, quality)
    if result == 0 then
        bahamut.gmCommands.info(player, 'additem', string.format('Added %d x %s.', quantity, label))
    else
        fail(player, string.format('The inventory could not accept %d x %s.', quantity, label))
    end
end

return commandObject
