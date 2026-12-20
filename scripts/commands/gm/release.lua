-----------------------------------
-- func: release [player]
-- desc: Releases the caller, or a named target, back to normal control.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 2,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('release', '[player]')

function commandObject.onTrigger(player, name)
    local target = player
    local label = 'yourself'

    if name ~= nil then
        target = getWorldManager():getPCInWorld(name)
        if target == nil then
            fail(player, bahamut.gmCommands.playerNotFound(name))
            return
        end

        label = target.actorName
    end

    getWorldManager():releasePlayer(target)
    bahamut.gmCommands.info(player, 'release', string.format('Released %s.', label))
end

return commandObject
