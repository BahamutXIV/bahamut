-----------------------------------
-- func: immortal [player]
-- desc: Toggles lethal-damage protection for the named player, else the selected player, else the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('immortal', '[player]')

function commandObject.onTrigger(player, name)
    local target = player
    if name ~= nil and name ~= '' then
        target = getWorldManager():getPCInWorld(name)
        if target == nil then
            fail(player, bahamut.gmCommands.playerNotFound(name))
            return
        end
    else
        local cursorTarget = player:getCursorTarget()
        if cursorTarget ~= nil and cursorTarget.className == 'Player' then
            target = cursorTarget
        end
    end

    getWorldManager():toggleImmortal(target)
end

return commandObject
