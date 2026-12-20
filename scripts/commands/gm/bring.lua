-----------------------------------
-- func: bring <player>
-- desc: Moves a connected player to the caller's position and zone.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('bring', '<player>')

function commandObject.onTrigger(player, name)
    if name == nil or name == '' then
        fail(player, 'A player name is required.')
        return
    end

    local target, problem = bahamut.gmCommands.resolvePlayer(player, name,
        bahamut.gmCommands.targetMode.SELF)
    if target == nil then
        bahamut.gmCommands.error(player, 'bring', problem)
        return
    end

    if target.actorId == player.actorId then
        bahamut.gmCommands.error(player, 'bring', 'You cannot bring yourself.')
        return
    end

    -- The world refuses a move that ends in content or a private area without
    -- saying so. Another player's handle cannot read its own content state.
    if player:getContentGroupId() ~= 0 or player:getPrivateArea() ~= nil then
        bahamut.gmCommands.error(player, 'bring', 'Leave the duty or private area first.')
        return
    end

    if bahamut.gmCommands.refuseUnreadyMove(player, 'bring') then
        return
    end

    if target:isReadyForPositionChange() ~= true then
        bahamut.gmCommands.error(player, 'bring',
            string.format('%s is not ready to move. Retry shortly.', target:getName()))
        return
    end

    getWorldManager():movePlayerToActor(target, player)
    bahamut.gmCommands.info(player, 'bring',
        string.format('Requested moving %s to %s.', target:getName(), player:getName()))
end

return commandObject
