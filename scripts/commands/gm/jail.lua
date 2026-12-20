-----------------------------------
-- func: jail <player>
-- desc: Sends a connected player to the jail zone.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('jail', '<player>')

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

    getWorldManager():jailPlayer(target)
    bahamut.gmCommands.info(player, 'jail', string.format('Requested jail for %s.', target:getName()))
end

return commandObject
