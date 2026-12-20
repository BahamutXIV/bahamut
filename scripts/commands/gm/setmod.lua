-----------------------------------
-- func: setmod <modifier> <amount> [player]
-- desc: Sets a numeric modifier on the named player or the selected player.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}


local fail = bahamut.gmCommands.usageReporter('setmod', '<modifier> <amount> [player]')

function commandObject.onTrigger(player, argument)
    local modifierText, amountText, targetName
    if argument ~= nil then
        modifierText, amountText, targetName = string.match(argument, '^%s*(%S+)%s+(%S+)%s*(.-)%s*$')
    end

    if targetName == '' then
        targetName = nil
    end

    local modifierId = tonumber(modifierText)
    local amount     = tonumber(amountText)
    if modifierText == nil then
        fail(player, 'A modifier and an amount are required.')
        return
    end

    if modifierId == nil or modifierId < 0 or modifierId > bahamut.utils.MAX_UINT32
        or modifierId ~= math.floor(modifierId) or amount == nil or amount ~= math.floor(amount)
        or amount < bahamut.utils.MIN_INT32 or amount > bahamut.utils.MAX_INT32 then
        fail(player, string.format(
            'Modifier must be a whole number from 0 to %d and amount a whole number from %d to %d '
            .. '(got modifier "%s", amount "%s").',
            bahamut.utils.MAX_UINT32, bahamut.utils.MIN_INT32, bahamut.utils.MAX_INT32, modifierText, amountText))
        return
    end

    local target
    if targetName ~= nil then
        target = getWorldManager():getPCInWorld(targetName)
        if target == nil then
            fail(player, bahamut.gmCommands.playerNotFound(targetName))
            return
        end
    else
        target = player:getCursorTarget()
    end

    if target == nil or target.className ~= 'Player' then
        fail(player, 'Select a player or give the name of a connected player.')
        return
    end

    target:setMod(modifierId, amount)
    bahamut.gmCommands.info(player, 'setmod',
        string.format('Set modifier %d on %s to %d.', modifierId, target:getName(), amount))
end

return commandObject
