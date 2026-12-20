-----------------------------------
-- func: despawnmob <bnpc id>
-- desc: Despawns an ambient mob by bnpc id.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'i',
}

local fail             = bahamut.gmCommands.usageReporter('despawnmob', '<bnpc id>')

function commandObject.onTrigger(player, bnpcId)
    if bnpcId == nil or bnpcId <= 0 then
        fail(player, 'Bnpc id must be a whole number of at least 1' .. bahamut.gmCommands.got(bnpcId) .. '.')
        return
    end

    local worldManager = getWorldManager()
    worldManager:despawnAmbientMob(bnpcId)
    bahamut.gmCommands.info(player, 'despawnmob', string.format('Requested despawn of bnpc %d.', bnpcId))
end

return commandObject
