-----------------------------------
-- Command: Trade Offer
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, name, arg1, arg2, arg3, actorId)
    local target = bahamut.eventActor.idOf(actorId or name)
    if target ~= nil then
        getWorldManager():requestWorldTradeOffer(player, target)
    end

    player:endEvent()
end

return commandObject
