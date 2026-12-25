-----------------------------------
-- func: calamity [on|off]
-- desc: Reports or toggles Calamity mode for every player on this map process.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('calamity', '[on|off]')

-- Special-event work 20 is Calamity mode.
local calamityWork     = 20

function commandObject.onTrigger(player, stateArg)
    if stateArg == nil or stateArg == '' then
        local state = player:getSpecialEventWork() == calamityWork and 'on' or 'off'
        bahamut.gmCommands.info(player, 'calamity', string.format('Calamity mode is %s.', state))
        return
    end

    local state = string.lower(stateArg)
    if state ~= 'on' and state ~= 'off' then
        fail(player, 'State must be on or off' .. bahamut.gmCommands.got(stateArg) .. '.')
        return
    end

    player:setCalamityMode(state == 'on')
    bahamut.gmCommands.info(player, 'calamity', string.format('Calamity mode set to %s.', state))
end

return commandObject
