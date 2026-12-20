-----------------------------------
-- func: ferry
-- desc: Registers the caller at the ferry dock they stand on and sails as soon as they reach the waiting pad.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = '',
}

function commandObject.onTrigger(player)
    local attendant = bahamut.ferry.getAttendantClass(player:getZoneId())
    if attendant == nil then
        bahamut.gmCommands.error(player, 'ferry', 'Stand on a ferry dock first.')
        return
    end

    local result = player:ferryCommand('depart', attendant)
    if result.status ~= 'departing' then
        bahamut.gmCommands.error(player, 'ferry', 'The ferry cannot take you now: ' .. tostring(result.status) .. '.')
        return
    end

    bahamut.gmCommands.info(player, 'ferry', 'The ferry departs once you reach the waiting pad.')
end

return commandObject
