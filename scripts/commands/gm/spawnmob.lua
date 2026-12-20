-----------------------------------
-- func: spawnmob <bnpc id>
-- desc: Spawns an ambient mob by bnpc id.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'i',
}

local fail             = bahamut.gmCommands.usageReporter('spawnmob', '<bnpc id>')

function commandObject.onTrigger(player, bnpcId)
    if bnpcId == nil or bnpcId <= 0 then
        fail(player, 'Bnpc id must be a whole number of at least 1' .. bahamut.gmCommands.got(bnpcId) .. '.')
        return
    end

    local worldManager = getWorldManager()
    worldManager:spawnAmbientMob(bnpcId)
    bahamut.gmCommands.info(player, 'spawnmob', string.format('Requested spawn of bnpc %d.', bnpcId))
end

return commandObject
