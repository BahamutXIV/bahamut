-----------------------------------
-- NPC: Opening Stoper Uldah
-- Actor Class ID: 1090373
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
        getWorldManager():movePlayerInZone(player, 5.364, 196.000, 133.656, -2.849)
    end

    player:endEvent()
end

return entity
