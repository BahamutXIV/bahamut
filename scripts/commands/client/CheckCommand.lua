-----------------------------------
-- Command: Check
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, commandactor, triggerName, arg1, arg2, arg3, arg4, checkedActorId)
    checkedActorId = bahamut.eventActor.idOf(checkedActorId)

    local actor = player:getActorInInstance(checkedActorId)

    if actor ~= nil then
        player:examinePlayer(actor)
    end

    player:endEvent()
end

return commandObject
