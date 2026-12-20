-----------------------------------
-- Command: Logout
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, command, triggerName)
    local choice = callClientFunction(player, 'delegateCommand', command, 'eventConfirm')

    -- Close the event before the terminal packet; the runtime test asserts
    -- EndEvent precedes quit or logout.
    player:endEvent()

    if choice == 1 then
        player:quitGame()
    elseif choice == 2 then
        player:logout()
    end
end

return commandObject
