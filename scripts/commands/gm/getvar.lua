-----------------------------------
-- func: getvar <name> [player]
-- desc: Prints one character variable from a named, selected, or calling player.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('getvar', '<name> [player]')

function commandObject.onTrigger(player, argument)
    local name, targetName = string.match(argument or '', '^%s*(%S+)%s*(.-)%s*$')
    if name == nil then
        fail(player, 'A variable name is required.')
        return
    end

    local target, refusal = bahamut.gmCommands.resolvePlayer(player,
        targetName ~= '' and targetName or nil, bahamut.gmCommands.targetMode.CURSOR_PLAYER)
    if target == nil then
        bahamut.gmCommands.error(player, 'getvar', refusal)
        return
    end

    bahamut.gmCommands.info(player, 'getvar',
        string.format("%s's character variable '%s': %d",
            target:getName(), name, target:getCharVar(name)))
end

return commandObject
