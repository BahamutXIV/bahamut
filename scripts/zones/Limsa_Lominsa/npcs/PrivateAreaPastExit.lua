-----------------------------------
-- NPC: PrivateAreaPastExit
-- Actor Class ID: 1290002
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.init(npc)
    return false, false, 0, 0
end

function entity.onEventStarted(player, npc, triggerName)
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
