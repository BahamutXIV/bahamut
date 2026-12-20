-----------------------------------
-- func: nudge [distance] [up|down]
-- desc: Moves the caller along the current facing or vertically.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 2,
    parameters = 'ss',
}

local vertical         =
{
    UP = 1,
    U = 1,
    ['+'] = 1,
    ASCEND = 1,
    DOWN = -1,
    D = -1,
    ['-'] = -1,
    DESCEND = -1,
}

local fail             = bahamut.gmCommands.usageReporter('nudge', '[distance] [up|down]')

function commandObject.onTrigger(player, arg1, arg2)
    local distance, direction = bahamut.gmCommands.parseMovement(arg1, arg2, vertical, 'up or down')
    if distance == nil then
        fail(player, direction)
        return
    end

    if bahamut.gmCommands.refuseUnreadyMove(player, 'nudge') then
        return
    end

    local pos = player:getPos()
    local x, y, z, rotation = pos[0], pos[1], pos[2], pos[3]
    local message
    if direction == 1 then
        y = y + distance
        message = string.format('Positioning up %s yalms.', distance)
    elseif direction == -1 then
        y = y - distance
        message = string.format('Positioning down %s yalms.', distance)
    else
        local angle = rotation + math.pi / 2
        x = x - distance * math.cos(angle)
        z = z + distance * math.sin(angle)
        message = string.format('Positioning forward %s yalms.', distance)
        if distance < 0 then
            message = string.format('Positioning back %s yalms.', -distance)
        end
    end

    getWorldManager():movePlayerInZone(player, x, y, z, rotation, bahamut.spawn.NO_ANIM1)
    bahamut.gmCommands.info(player, 'nudge', message)
end

return commandObject
