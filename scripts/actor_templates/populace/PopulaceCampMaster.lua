-----------------------------------
-- Template: Populace Camp Master
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if bahamut and bahamut.guildleve and bahamut.guildleve.handleDeliveryEvent
        and bahamut.guildleve.handleDeliveryEvent(player) then
        return
    end

    local favLocation = callClientFunction(player, 'defTalk', player, 0, bahamut.aetheryte.CAMP_BALD_KNOLL, bahamut.aetheryte.CAMP_BLOODSHORE)


    player:endEvent()
end

return entity
