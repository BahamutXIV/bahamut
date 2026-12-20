-----------------------------------
-- func: nudgenpc [distance] [up|down|left|right|rotate]
-- desc: Moves the selected non-player actor relative to its current position.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'ss',
}

local directions       =
{
    UP = 1,
    U = 1,
    ['+'] = 1,
    ASCEND = 1,
    DOWN = -1,
    D = -1,
    ['-'] = -1,
    DESCEND = -1,
    RIGHT = 2,
    R = 2,
    LEFT = -2,
    L = -2,
    ROTATE = 3,
    ORIENTATION = 3,
    O = 3,
    ROT = 3,
}

local fail             = bahamut.gmCommands.usageReporter('nudgenpc', '[distance] [up|down|left|right|rotate]')

function commandObject.onTrigger(player, arg1, arg2)
    local target = player:getCursorTarget()
    if target == nil then
        fail(player, 'Select a target first.')
        return
    end

    local distance, direction = bahamut.gmCommands.parseMovement(arg1, arg2, directions,
        'up, down, left, right, or rotate')
    if distance == nil then
        fail(player, direction)
        return
    end

    local pos = target:getPos()
    local x, y, z, rotation = pos[0], pos[1], pos[2], pos[3]
    local angle = rotation + math.pi / 2
    if direction == 1 then
        y = y + distance
    elseif direction == -1 then
        y = y - distance
    elseif direction == 2 then
        x = x - distance * math.cos(angle - math.pi / 2)
        z = z + distance * math.sin(angle - math.pi / 2)
    elseif direction == -2 then
        x = x - distance * math.cos(angle + math.pi / 2)
        z = z + distance * math.sin(angle + math.pi / 2)
    elseif direction == 3 then
        rotation = distance
    else
        x = x - distance * math.cos(angle)
        z = z + distance * math.sin(angle)
    end

    target:moveTo(x, y, z, rotation, 2)
    bahamut.gmCommands.info(player, 'nudgenpc',
        string.format('Moved %s to %.3f, %.3f, %.3f, %.3f', target.actorName, x, y, z, rotation))
end

return commandObject
