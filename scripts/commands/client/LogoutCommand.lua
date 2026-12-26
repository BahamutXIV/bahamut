-----------------------------------
-- Command: Logout
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, command, triggerName)
    local choice = callClientFunction(player, 'delegateCommand', command, 'eventConfirm')

    -- CALIBRATION: an engaged player sits out the client's battle countdown first.
    -- Only true, 1 is a completed count: xivl-client-scripts:docs/logout-command-contract.md#methods
    if (choice == 1 or choice == 2) and player:isEngaged() then
        local answered, answer = callClientFunction(player, 'delegateCommand', command, 'eventCountDown')
        if answered ~= true or answer ~= 1 then
            choice = nil
        end
    end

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
