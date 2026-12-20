-----------------------------------
-- Template: Private Area Past Exit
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
        if player:getPrivateArea() ~= nil then
            getWorldManager():warpToPublicArea(player)
        end
    end

    player:endEvent()
end

return entity
