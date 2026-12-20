-----------------------------------
-- func: animation <animation id>
-- desc: Plays an animation on the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('animation', '<animation id>')

function commandObject.onTrigger(player, argument)
    local animationId = tonumber(argument)
    if animationId == nil or animationId < 0 or animationId > 0xFFFFFFFF or animationId ~= math.floor(animationId) then
        fail(player, 'Animation id must be a whole number from 0 to 4294967295' .. bahamut.gmCommands.got(argument) .. '.')
        return
    end

    player:playAnimation(animationId)
    bahamut.gmCommands.info(player, 'animation', string.format('Requested animation %.14g.', animationId))
end

return commandObject
