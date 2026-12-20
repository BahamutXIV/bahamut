-----------------------------------
-- func: hp <amount> [player]
-- desc: Sets the health of the named player, else the caller's target (player or mob), else the caller. 0 knocks out a player and kills a mob.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('hp', '<amount> [player]')

function commandObject.onTrigger(player, argument)
    local amountText, targetName = bahamut.gmCommands.parseAmountTarget(argument)

    local amount = tonumber(amountText)

    local target, problem = bahamut.gmCommands.resolvePlayer(player, targetName,
        bahamut.gmCommands.targetMode.CURSOR_ACTOR)
    if target == nil then
        fail(player, problem)
        return
    end

    if amount == nil or amount < 0 or amount ~= math.floor(amount) then
        fail(player, 'HP must be a whole number of at least 0' .. bahamut.gmCommands.got(amountText) .. '.')
        return
    end

    if not target:isAlive() then
        bahamut.gmCommands.error(player, 'hp', target:getName() .. ' is currently dead.')
        return
    end

    target:setHP(amount)
    bahamut.gmCommands.info(player, 'hp',
        string.format("Requested %s's HP set to %d.", target:getName(), amount))
end

return commandObject
