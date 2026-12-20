-----------------------------------
-- Command: Party Kick
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, name, arg2, arg3, arg4, actorId)
    local worldMaster = getWorldMaster()

    -- Leadership here only suppresses the request; the world service is the
    -- authority and rejects a non-leader oust on its own.
    if player:isPartyLeader() then
        local target = bahamut.eventActor.idOf(name or actorId)
        if target ~= nil then
            getWorldManager():requestWorldPartyKick(player, target)
        end
    else
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.LEADER_ONLY, bahamut.messageType.SYSTEM)
    end

    player:endEvent()
end

return commandObject
