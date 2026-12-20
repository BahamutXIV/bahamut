-----------------------------------
-- func: send <target> | <destination>
-- desc: Sends a player to another player or to a zone.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 'b',
}

local fail             = bahamut.gmCommands.usageReporter('send', '<target> | <destination>')

local function moveToPlayer(worldManager, target, destination)
    local destinationPlayer = worldManager:getPCInWorld(destination)
    if destinationPlayer == nil then
        return false
    end

    worldManager:movePlayerToActor(target, destinationPlayer)
    return true
end

function commandObject.onTrigger(player, rawLine)
    if rawLine == nil then
        fail(player, 'A target and a destination are required.')
        return
    end

    local prefix = string.lower(string.sub(rawLine, 1, 5))
    if prefix ~= '!send' or string.sub(rawLine, 6, 6) ~= ' ' then
        fail(player, 'A target and a destination are required.')
        return
    end

    local argumentText = bahamut.gmCommands.trim(string.sub(rawLine, 7))
    if argumentText == '' then
        fail(player, 'A target and a destination are required.')
        return
    end

    local separator = string.find(argumentText, '|', 1, true)
    if separator == nil or string.find(argumentText, '|', separator + 1, true) ~= nil then
        fail(player, 'Separate the target and destination with exactly one "|".')
        return
    end

    local targetName = bahamut.gmCommands.trim(string.sub(argumentText, 1, separator - 1))
    local destination = bahamut.gmCommands.trim(string.sub(argumentText, separator + 1))
    if targetName == '' or destination == '' or not bahamut.gmCommands.isPlainText(targetName) or not bahamut.gmCommands.isPlainText(destination) then
        fail(player, 'Target and destination must be plain printable ASCII text.')
        return
    end

    local worldManager = getWorldManager()
    local target = worldManager:getPCInWorld(targetName)
    if target == nil then
        fail(player, bahamut.gmCommands.playerNotFound(targetName))
        return
    end

    if moveToPlayer(worldManager, target, destination) then
        return
    end

    local zoneId = bahamut.gmCommands.zoneDestination(destination)
    if zoneId == nil then
        fail(player, string.format('Destination "%s" is not a player or zone.', destination))
        return
    end

    bahamut.gmCommands.moveToZone(target, zoneId)
end

return commandObject
