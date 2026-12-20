-----------------------------------
-- func: setmaxmp <amount> [player]
-- desc: Sets maximum MP and restores the caller or named player to full.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('setmaxmp', '<amount> [player]')

function commandObject.onTrigger(player, argument)
    local amountText, targetName = bahamut.gmCommands.parseAmountTarget(argument)

    local amount = tonumber(amountText)
    if amount == nil or amount < 1 or amount > bahamut.utils.MAX_UINT16 or amount ~= math.floor(amount) then
        fail(player, 'Max MP must be a whole number from 1 to 65535' .. bahamut.gmCommands.got(amountText) .. '.')
        return
    end

    local target, problem = bahamut.gmCommands.resolvePlayer(player, targetName,
        bahamut.gmCommands.targetMode.SELF)
    if target == nil then
        fail(player, problem)
        return
    end

    target:setMaxMP(amount)
    bahamut.gmCommands.info(player, 'setmaxmp',
        string.format("Requested %s's max MP set to %d.", target:getName(), amount))
end

return commandObject
