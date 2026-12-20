-----------------------------------
-- func: spawnactor <actor class id>
-- desc: Spawns a known generic NPC or content actor at the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'i',
}

local fail             = bahamut.gmCommands.usageReporter('spawnactor', '<actor class id>')

function commandObject.onTrigger(player, actorClassId)
    if actorClassId == nil or actorClassId <= 0 then
        fail(player, 'Actor class id must be a whole number of at least 1' .. bahamut.gmCommands.got(actorClassId) .. '.')
        return
    end

    local pos = player:getPos()
    getWorldManager():spawnActor(actorClassId, pos[0], pos[1], pos[2], pos[3])
    bahamut.gmCommands.info(player, 'spawnactor',
        string.format('Requested spawn of actor class %d at your position.', actorClassId))
end

return commandObject
