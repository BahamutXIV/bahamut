-----------------------------------
-- func: raise [player]
-- desc: Revives the caller or a named connected player.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('raise', '[player]')

function commandObject.onTrigger(player, targetName)
    local target, problem = bahamut.gmCommands.resolvePlayer(player, targetName,
        bahamut.gmCommands.targetMode.SELF)
    if target == nil then
        fail(player, problem)
        return
    end

    if not target:isDead() then
        bahamut.gmCommands.error(player, 'raise', target:getName() .. ' is not dead.')
        return
    end

    target:raise()
    bahamut.gmCommands.info(player, 'raise', string.format('Requested a raise for %s.', target:getName()))
end

return commandObject
