-----------------------------------
-- func: setlocalvar <name> <value> [player]
-- desc: Requests a local variable change on the named player, else the caller. Local variables last until logout.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('setlocalvar', '<name> <value> [player]')

local UINT32_MAX       = 4294967295

function commandObject.onTrigger(player, argument)
    local name, valueText, targetName = string.match(argument or '', '^%s*(%S+)%s+(%S+)%s*(.-)%s*$')
    if name == nil then
        fail(player, 'A local variable name and a value are required.')
        return
    end

    local value = string.match(valueText, '^%d+$') and tonumber(valueText) or nil
    if value == nil or value > UINT32_MAX then
        fail(player, 'Value must be a whole number from 0 to 4294967295' ..
            bahamut.gmCommands.got(valueText) .. '.')
        return
    end

    local target, refusal = bahamut.gmCommands.resolveLocalPlayer(player, targetName ~= '' and targetName or nil)
    if target == nil then
        bahamut.gmCommands.error(player, 'setlocalvar', refusal)
        return
    end

    target:setLocalVar(name, value)
    bahamut.gmCommands.info(player, 'setlocalvar',
        string.format("Requested local variable '%s' = %.0f for %s.", name, value, target:getName()))
end

return commandObject
