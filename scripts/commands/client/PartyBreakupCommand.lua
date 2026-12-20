-----------------------------------
-- Command: Party Breakup
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName)
    local worldMaster = getWorldMaster()

    -- Leadership here only suppresses the request; the world service is the
    -- authority and rejects a non-leader disband on its own.
    if player:isPartyLeader() then
        getWorldManager():requestWorldPartyDisband(player)
    else
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.LEADER_ONLY, bahamut.messageType.SYSTEM)
    end

    player:endEvent()
end

return commandObject
