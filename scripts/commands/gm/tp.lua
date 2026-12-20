-----------------------------------
-- func: tp <amount> [player]
-- desc: Sets the caller's, selected player's, or named player's tactical points.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('tp', '<amount> [player]')

function commandObject.onTrigger(player, argument)
    local amountText, targetName = bahamut.gmCommands.parseAmountTarget(argument)

    local amount = tonumber(amountText)

    local target, problem = bahamut.gmCommands.resolvePlayer(player, targetName,
        bahamut.gmCommands.targetMode.CURSOR_PLAYER)
    if target == nil then
        fail(player, problem)
        return
    end

    if amount == nil or amount < 0 or amount ~= math.floor(amount) then
        fail(player, 'TP must be a whole number of at least 0' .. bahamut.gmCommands.got(amountText) .. '.')
        return
    end

    if not target:isAlive() then
        bahamut.gmCommands.error(player, 'tp', target:getName() .. ' is currently dead.')
        return
    end

    target:setTP(amount)
    bahamut.gmCommands.info(player, 'tp',
        string.format("Requested %s's TP set to %d.", target:getName(), amount))
end

return commandObject
