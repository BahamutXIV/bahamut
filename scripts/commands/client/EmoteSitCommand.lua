-----------------------------------
-- Command: Emote Sit
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, emoteId)
    if player:getState() == bahamut.actorState.PASSIVE then
        if emoteId == 0x2712 then
            player:changeState(bahamut.actorState.SITTING_ONOBJ)
        else
            player:changeState(bahamut.actorState.SITTING_ONFLOOR)
        end
    else
        player:changeState(bahamut.actorState.PASSIVE)
    end

    player:endEvent()
end

function commandObject.onEventUpdate(player, npc)
end

return commandObject
