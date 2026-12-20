-----------------------------------
-- func: pos [player] | <x> <y> <z> [zone] [player]
-- desc: Moves a player to x y z, optionally in another zone. With a player name only, or bare, prints that player's or the caller's position.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 2,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('pos', '[player] | <x> <y> <z> [zone] [player]')

local function splitArgs(arg)
    local args = {}
    for value in string.gmatch(arg, '%S+') do
        table.insert(args, value)
    end

    return args
end

local function printPosition(player, target)
    local pos = target:getPos()
    local message = string.format(
        'X:%.3f Y:%.3f Z:%.3f (Rotation: %.3f) Zone:%d',
        pos[0], pos[1], pos[2], pos[3], pos[4])
    local privateArea = target:getPrivateArea()
    if privateArea ~= nil then
        message = message .. string.format(' PA:%s/%d', privateArea.name, privateArea.type)
    end

    bahamut.gmCommands.info(player, 'pos', message)
end

function commandObject.onTrigger(player, arg)
    if arg == nil then
        printPosition(player, player)
        return
    end

    local args = splitArgs(arg)
    local x = tonumber(args[1])
    local y = tonumber(args[2])
    local z = tonumber(args[3])
    local zoneId
    local targetName

    if x == nil and args[1] ~= nil then
        targetName = arg
    elseif x == nil or y == nil or z == nil then
        fail(player, 'Coordinates x, y, and z must be numbers.')
        return
    elseif not bahamut.utils.isFinite(x) or not bahamut.utils.isFinite(y) or not bahamut.utils.isFinite(z) then
        fail(player, 'Coordinates x, y, and z must be finite numbers.')
        return
    else
        local fourth = tonumber(args[4])
        if fourth ~= nil and not bahamut.utils.isFinite(fourth) then
            fail(player, 'Zone must be a finite number.')
            return
        end

        local targetStart = 4
        if fourth ~= nil then
            zoneId = fourth
            targetStart = 5
        end

        if args[targetStart] ~= nil then
            targetName = table.concat(args, ' ', targetStart)
        end
    end

    local target, problem = bahamut.gmCommands.resolvePlayer(player, targetName,
        bahamut.gmCommands.targetMode.SELF)
    if target == nil then
        fail(player, problem)
        return
    end

    if x == nil then
        printPosition(player, target)
        return
    end

    local targetPos = target:getPos()
    zoneId = zoneId or targetPos[4]
    local worldManager = getWorldManager()
    if worldManager:getArea(zoneId) == nil then
        fail(player, string.format('Unknown zone %d.', zoneId))
        return
    end

    if target:isReadyForPositionChange() ~= true then
        bahamut.gmCommands.error(player, 'pos',
            'The target is not ready to move. Retry shortly.')
        return
    end

    if zoneId == targetPos[4] then
        worldManager:movePlayerInZone(target, x, y, z, 0.000, bahamut.spawn.NO_ANIM1)
    else
        worldManager:changeZone(target, nil, 0, bahamut.spawn.ANIM1, x, y, z, 0.000, zoneId)
    end

    if target.actorId ~= player.actorId then
        bahamut.gmCommands.info(player, 'pos',
            string.format('Moved %s to (%.3f, %.3f, %.3f) in zone %d.', target.actorName, x, y, z, zoneId))
    end
end

return commandObject
