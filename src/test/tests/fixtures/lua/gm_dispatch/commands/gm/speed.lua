-----------------------------------
-- GM Command: speed
-- desc: Sets absolute movement speed or restores the normal profile.
-----------------------------------

local commandObject = {}
-- This isolated fixture has no generated message enum.
local kMessageTypeSystem = 32

commandObject.cmdprops =
{
    permission = 2,
    parameters = 's',
}

function commandObject.onTrigger(player, value)
    if value == 'reset' then
        player:setMovementSpeed()
        player:sendMessage(kMessageTypeSystem, '', 'movement speed reset to normal')
        return
    end

    local speed = tonumber(value)
    if speed == nil or speed ~= speed or speed < 0 or speed > 255 then
        player:sendMessage(kMessageTypeSystem, '', 'usage: !speed <0-255|reset>')
        return
    end

    player:setMovementSpeed(speed)
    player:sendMessage(kMessageTypeSystem, '', string.format('movement speed set to %g', speed))
end

return commandObject
