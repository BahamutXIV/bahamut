-----------------------------------
-- func: online
-- desc: Prints how many players are on this map process, then the name and zone of up to 8 of them.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = '',
}

local MAX_LISTED = 8

function commandObject.onTrigger(player)
    local online = getWorldManager():getOnlinePlayers()
    bahamut.gmCommands.info(player, 'online', string.format('Players online: %d', #online))
    for index = 1, math.min(#online, MAX_LISTED) do
        player:sendMessage(bahamut.messageType.SYSTEM, '',
            string.format('%d. %s - %s', index, online[index].name, online[index].zone))
    end
end

return commandObject
