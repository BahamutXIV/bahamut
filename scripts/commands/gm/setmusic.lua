-----------------------------------
-- func: setmusic <type> <song id>
-- desc: Changes the caller's music using a 1.x track mode and song id.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'ii',
}

local fail             = bahamut.gmCommands.usageReporter('setmusic', '<type 0-65535> <song id 0-65535>')

function commandObject.onTrigger(player, typeId, songId)
    if typeId == nil or typeId < 0 or typeId > 65535 then
        fail(player, 'Music type must be from 0 to 65535' .. bahamut.gmCommands.got(typeId) .. '.')
        return
    end

    if songId == nil or songId < 0 or songId > 65535 then
        fail(player, 'Song id must be from 0 to 65535' .. bahamut.gmCommands.got(songId) .. '.')
        return
    end

    player:changeMusic(typeId, songId)
    bahamut.gmCommands.info(player, 'setmusic',
        string.format('Requested music type %d, song %d.', typeId, songId))
end

return commandObject
