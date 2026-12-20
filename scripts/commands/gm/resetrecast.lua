-----------------------------------
-- func: resetrecast [player]
-- desc: Clears the recasts of the caller or a named player on this map process.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

function commandObject.onTrigger(player, targetName)
    local target = bahamut.gmCommands.resolvePlayer(player, targetName,
        bahamut.gmCommands.targetMode.SELF)
    if target == nil then
        bahamut.gmCommands.error(player, 'resetrecast',
            string.format('%s is not on this map process.', targetName))
        return
    end

    target:resetRecasts()
end

return commandObject
