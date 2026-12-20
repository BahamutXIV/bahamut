-----------------------------------
-- NPC: Openingstoper Gridania
-- Actor Class ID: 1090384
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    if triggerName == 'caution' then
        local worldMaster = getWorldMaster()
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.LEAVING_INSTANCE, bahamut.messageType.SYSTEM)
    elseif triggerName == 'exit' then
        getWorldManager():movePlayerInZone(player, 356.090, 3.740, -701.620, -1.400)
    end

    player:endEvent()
end

return entity
