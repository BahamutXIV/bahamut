-----------------------------------
-- func: setvar <name> <value> [player]
-- desc: Requests a character variable change on the named player, else the caller. Quest[ variables are refused; use quest set.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('setvar', '<name> <value> [player]')

local INT32_MIN        = -2147483648
local INT32_MAX        = 2147483647

function commandObject.onTrigger(player, argument)
    local name, valueText, targetName = string.match(argument or '', '^%s*(%S+)%s+(%S+)%s*(.-)%s*$')
    if name == nil then
        fail(player, 'A variable name and a value are required.')
        return
    end

    local value = string.match(valueText, '^[+-]?%d+$') and tonumber(valueText) or nil
    if value == nil or value < INT32_MIN or value > INT32_MAX then
        fail(player, 'Value must be a whole number from -2147483648 to 2147483647' ..
            bahamut.gmCommands.got(valueText) .. '.')
        return
    end

    -- Variable names compare without case in the database.
    if string.lower(string.sub(name, 1, 6)) == 'quest[' then
        bahamut.gmCommands.error(player, 'setvar',
            'Quest progress does not change through this command; use !quest set.')
        return
    end

    local target, refusal = bahamut.gmCommands.resolveLocalPlayer(player, targetName ~= '' and targetName or nil)
    if target == nil then
        bahamut.gmCommands.error(player, 'setvar', refusal)
        return
    end

    target:setCharVar(name, value)
    bahamut.gmCommands.info(player, 'setvar',
        string.format("Requested character variable '%s' = %d for %s.", name, value, target:getName()))
end

return commandObject
