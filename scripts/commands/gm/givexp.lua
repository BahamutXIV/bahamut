-----------------------------------
-- func: givexp <amount>
-- desc: Adds experience to the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'i',
}


local fail = bahamut.gmCommands.usageReporter('givexp', '<amount>')

function commandObject.onTrigger(player, amount)
    if amount == nil or amount < 1 or amount > bahamut.utils.MAX_UINT32
        or amount ~= math.floor(amount) then
        fail(player, string.format('Experience amount must be a whole number from 1 to %d%s.',
            bahamut.utils.MAX_UINT32, bahamut.gmCommands.got(amount)))
        return
    end

    player:addExp(amount)
    bahamut.gmCommands.info(player, 'givexp', string.format('Added %d experience.', amount))
end

return commandObject
