-----------------------------------
-- func: dalamud <0|1>
-- desc: Selects Dalamud sky scene state 0 or 1.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'i',
}

local fail             = bahamut.gmCommands.usageReporter('dalamud', '<0|1>')

function commandObject.onTrigger(player, state)
    if state ~= 0 and state ~= 1 then
        fail(player, 'Dalamud state must be 0 or 1' .. bahamut.gmCommands.got(state) .. '.')
        return
    end

    player:getZone():setDalamud(state)
    bahamut.gmCommands.info(player, 'dalamud', string.format('Dalamud scene state set to %d.', state))
end

return commandObject
