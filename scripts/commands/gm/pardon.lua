-----------------------------------
-- func: pardon <player>
-- desc: Returns a jailed player to their saved origin.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('pardon', '<player>')

function commandObject.onTrigger(player, name)
    if name == nil or name == '' then
        fail(player, 'A player name is required.')
        return
    end

    local target, problem = bahamut.gmCommands.resolvePlayer(player, name,
        bahamut.gmCommands.targetMode.SELF)
    if target == nil then
        fail(player, problem)
        return
    end

    getWorldManager():pardonPlayer(target)
    bahamut.gmCommands.info(player, 'pardon', string.format('Requested pardon for %s.', target:getName()))
end

return commandObject
