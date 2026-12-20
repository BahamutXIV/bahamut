-----------------------------------
-- Command: Activate
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, command, triggerName)
    -- 21001 Active Mode draws, 21002 Passive Mode sheathes. The client
    -- only sends the id its own main state allows, so its request wins
    -- over whatever state the server currently believes.
    player:setBattleMode(command.actorId)
    player:endEvent()
    sendSignal('playerActive')
end

return commandObject
