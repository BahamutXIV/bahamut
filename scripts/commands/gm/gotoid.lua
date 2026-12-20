-----------------------------------
-- func: gotoid <actor id>
-- desc: Teleports the caller to any actor (player, npc, or mob) by numeric actor id.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 2,
    parameters = 'i',
}

local fail             = bahamut.gmCommands.usageReporter('gotoid', '<actor id>')

function commandObject.onTrigger(player, actorId)
    if actorId == nil or actorId < 1 then
        fail(player, 'Actor id must be a whole number of at least 1' .. bahamut.gmCommands.got(actorId) .. '.')
        return
    end

    if player:getContentGroupId() ~= 0 then
        bahamut.gmCommands.error(player, 'gotoid', 'Leave the duty first.')
        return
    end

    if bahamut.gmCommands.refuseUnreadyMove(player, 'gotoid') then
        return
    end

    getWorldManager():warpToActor(actorId)
end

return commandObject
