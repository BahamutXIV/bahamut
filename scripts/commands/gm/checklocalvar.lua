-----------------------------------
-- func: checklocalvar <name> [player]
-- desc: Prints one local variable from a named, selected, or calling player.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('checklocalvar', '<name> [player]')

function commandObject.onTrigger(player, argument)
    local name, targetName = string.match(argument or '', '^%s*(%S+)%s*(.-)%s*$')
    if name == nil then
        fail(player, 'A local variable name is required.')
        return
    end

    local target
    if targetName ~= '' then
        target = getWorldManager():getPCInWorld(targetName)
        if target == nil then
            fail(player, bahamut.gmCommands.playerNotFound(targetName))
            return
        end
    else
        target = player:getCursorTarget()
        if target == nil or target.className ~= 'Player' then
            target = player
        end
    end

    bahamut.gmCommands.info(player, 'checklocalvar',
        string.format("%s's local variable '%s': %u",
            target:getName(), name, target:getLocalVar(name)))
end

return commandObject
