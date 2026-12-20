-----------------------------------
-- func: mount <chocobo|goobbue|dismount>
-- desc: Mounts a chocobo or goobbue, or dismounts the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('mount', '<chocobo|goobbue|dismount>')

function commandObject.onTrigger(player, modeArg)
    local mode = modeArg ~= nil and string.lower(modeArg) or nil
    if mode == 'dismount' then
        if player:getMountState() == bahamut.mountState.NONE then
            fail(player, 'You are not mounted.')
            return
        end

        player:resetMusic()
        player:setMountState(bahamut.mountState.NONE)
        player:changeState(0)
        bahamut.gmCommands.info(player, 'mount', 'Requested dismount.')
        return
    end

    if player:getMountState() ~= bahamut.mountState.NONE then
        fail(player, 'Dismount before changing mounts.')
        return
    end

    if mode == 'chocobo' then
        player:changeMusic(bahamut.musicMode.FADE_IN, bahamut.musicSong.EORZEA_DE_CHOCOBO)
        player:setMountState(bahamut.mountState.CHOCOBO)
    elseif mode == 'goobbue' then
        player:changeMusic(bahamut.musicMode.FADE_IN, bahamut.musicSong.THE_RIDERS_BOON)
        player:setMountState(bahamut.mountState.GOOBBUE)
    else
        fail(player, modeArg == nil and 'A mount type is required. Use chocobo, goobbue, or dismount.'
            or string.format('Unknown mount "%s". Use chocobo, goobbue, or dismount.', modeArg))
        return
    end

    player:changeState(15)
    bahamut.gmCommands.info(player, 'mount', string.format('Requested %s mount.', mode))
end

return commandObject
