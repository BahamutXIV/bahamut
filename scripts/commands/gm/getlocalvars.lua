-----------------------------------
-- func: getlocalvars [actor]
-- desc: Lists every local variable of a named player, the selected target, or the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = 's',
}

function commandObject.onTrigger(player, argument)
    local targetName = string.match(argument or '', '^%s*(.-)%s*$')
    local target, refusal
    if targetName ~= '' then
        target, refusal = bahamut.gmCommands.resolveLocalPlayer(player, targetName)
        if target == nil then
            bahamut.gmCommands.error(player, 'getlocalvars', refusal)
            return
        end
    else
        target = player:getCursorTarget() or player
    end

    if target.getLocalVars == nil then
        bahamut.gmCommands.error(player, 'getlocalvars',
            string.format('%s has no local variables to list.', target:getName()))
        return
    end

    local variables = target:getLocalVars()
    if #variables == 0 then
        bahamut.gmCommands.info(player, 'getlocalvars',
            string.format('%s has no local variables.', target:getName()))
        return
    end

    bahamut.gmCommands.info(player, 'getlocalvars',
        string.format("%s's local variables: %d", target:getName(), #variables))
    for _, variable in ipairs(variables) do
        bahamut.gmCommands.info(player, 'getlocalvars',
            string.format('%s = %u', variable.name, variable.value))
    end
end

return commandObject
