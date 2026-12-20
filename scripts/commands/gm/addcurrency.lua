-----------------------------------
-- func: addcurrency <currency id or name> <amount>
-- desc: Adds currency to the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'qi',
}

local fail             = bahamut.gmCommands.usageReporter('addcurrency', '<currency id or name> <amount>')

function commandObject.onTrigger(player, currencyArg, amount)
    local currency, candidates = bahamut.itemLookup.resolveInCategory(currencyArg, 'Money/')
    if currency == nil then
        local message = 'A currency id or name is required.'
        if candidates ~= nil then
            message = string.format('Ambiguous currency "%s". Candidate Money IDs: %s.',
                tostring(currencyArg), table.concat(candidates, ', '))
        elseif currencyArg ~= nil then
            message = string.format('Unknown currency "%s".', tostring(currencyArg))
        end

        fail(player, message)
        return
    end

    local currencyId = currency.itemId
    local package    = player:getItemPackage(bahamut.inventoryLocation.CURRENCY)
    local current    = package:getItemCount(currencyId)
    if amount == nil or amount < 1 or amount > currency.maxStack - current
        or amount ~= math.floor(amount) then
        fail(player, string.format('Amount must be a whole number from 1 to %d%s.',
            currency.maxStack - current, bahamut.gmCommands.got(amount)))
        return
    end

    local label  = bahamut.gmCommands.itemLabel(currency)
    local result = package:addItem(currencyId, amount, 1)
    if result == 0 then
        bahamut.gmCommands.info(player, 'addcurrency', string.format('Added %d x %s.', amount, label))
    else
        bahamut.gmCommands.error(player, 'addcurrency',
            string.format('The currency package could not accept %d x %s.', amount, label))
    end
end

return commandObject
