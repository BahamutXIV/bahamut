-----------------------------------
-- Template: Opening Stoper F0B1
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if triggerName == 'caution' then
        local worldMaster = getWorldMaster()
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.LEAVING_INSTANCE, bahamut.messageType.SYSTEM)
    elseif triggerName == 'exit' then
        getWorldManager():movePlayerInZone(player, 5.000)
    end

    player:endEvent()
end

return entity
