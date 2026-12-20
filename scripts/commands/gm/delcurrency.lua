-----------------------------------
-- func: delcurrency <currency id or name> <amount>
-- desc: Removes currency from the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'qi',
}

local fail             = bahamut.gmCommands.usageReporter('delcurrency', '<currency id or name> <amount>')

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

    if amount == nil or amount < 1 or amount ~= math.floor(amount) then
        fail(player, 'Amount must be a whole number of at least 1' .. bahamut.gmCommands.got(amount) .. '.')
        return
    end

    local currencyId = currency.itemId
    local label      = bahamut.gmCommands.itemLabel(currency)
    local package    = player:getItemPackage(bahamut.inventoryLocation.CURRENCY)
    if not package:hasItem(currencyId, amount) then
        bahamut.gmCommands.error(player, 'delcurrency',
            string.format('You do not hold %d x %s.', amount, label))
        return
    end

    package:removeItem(currencyId, amount)
    bahamut.gmCommands.info(player, 'delcurrency',
        string.format('Requested removal of %d x %s.', amount, label))
end

return commandObject
