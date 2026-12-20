-----------------------------------
-- func: goto <player name>
-- desc: Teleports the caller to a named player's current position and zone.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 2,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('goto', '<player name>')

function commandObject.onTrigger(player, name)
    if name == nil then
        fail(player, 'A player name is required.')
        return
    end

    local target, problem = bahamut.gmCommands.resolvePlayer(player, name,
        bahamut.gmCommands.targetMode.SELF)
    if target == nil then
        fail(player, problem)
        return
    end

    if player:getContentGroupId() ~= 0 then
        bahamut.gmCommands.error(player, 'goto', 'Leave the duty first.')
        return
    end

    if bahamut.gmCommands.refuseUnreadyMove(player, 'goto') then
        return
    end

    getWorldManager():warpToActor(target)
end

return commandObject
