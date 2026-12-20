-----------------------------------
-- func: setstate <main state> <sub state>
-- desc: Sets the selected actor's main and sub state.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'ii',
}

local fail             = bahamut.gmCommands.usageReporter('setstate', '<main state> <sub state>')

function commandObject.onTrigger(player, mainState, subState)
    if mainState == nil or subState == nil then
        fail(player, 'A main state and a sub state are required.')
        return
    end

    if mainState < 0 or subState < 0 or mainState > bahamut.utils.MAX_UINT16 or subState > bahamut.utils.MAX_UINT16 then
        fail(player, string.format(
            'Main state and sub state must each be from 0 to 65535 (got main %.14g, sub %.14g).',
            mainState, subState))
        return
    end

    local target = player:getCursorTarget()
    if target == nil then
        fail(player, 'Select an actor first.')
        return
    end

    getWorldManager():setActorState(target, mainState, subState)
    bahamut.gmCommands.info(player, 'setstate',
        string.format('Requested main state %d, sub state %d for the selected actor.', mainState, subState))
end

return commandObject
