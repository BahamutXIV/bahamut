-----------------------------------
-- Template: Guildleve Bonus Treasure Box
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if triggerName == 'talkDefault' then
        -- Native GuildleveBonusChestOpenResult.Full = 1.
        if player:openGuildleveBonusChest() == 1 then
            player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.INVENTORY_FULL, bahamut.messageType.SYSTEM)
        end
    end

    player:endEvent()
end

return entity
