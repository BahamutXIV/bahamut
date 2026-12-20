-----------------------------------
-- func: speed <0-255|reset>
-- desc: Sets your movement speed from 0 to 255. Reset restores the configured speed profile.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 2,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('speed', '<0-255|reset>')

function commandObject.onTrigger(player, value)
    if value == 'reset' then
        player:setMovementSpeed()
        bahamut.gmCommands.info(player, 'speed', 'Movement speed reset to default.')
        return
    end

    local speed = tonumber(value)
    if speed == nil or speed ~= speed or speed < 0 or speed > 255 then
        fail(player, 'Speed must be a number from 0 to 255, or "reset"' .. bahamut.gmCommands.got(value) .. '.')
        return
    end

    player:setMovementSpeed(speed)
    bahamut.gmCommands.info(player, 'speed', string.format('Movement speed set to %g.', speed))
end

return commandObject
