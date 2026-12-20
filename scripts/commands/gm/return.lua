-----------------------------------
-- func: return
-- desc: Releases the caller's KO'd corpse to its homepoint.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

-- permission 0: retail Return is a universal player right while KO'd.
commandObject.cmdprops =
{
    permission = 0,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('return', '')

function commandObject.onTrigger(player, argument)
    if argument ~= nil and argument ~= '' then
        fail(player, 'This command takes no arguments.')
        return
    end

    if player:isAlive() then
        bahamut.gmCommands.error(player, 'return', "You are not KO'd.")
        return
    end

    player:returnHome()
    bahamut.gmCommands.info(player, 'return', 'Released to your homepoint.')
end

return commandObject
