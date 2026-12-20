-----------------------------------
-- Template: Populace Camp Sub Master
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

    local choice = callClientFunction(player, 'talkWelcome', player, 1, false)

    if choice == 1 then
        if bahamut.crafting ~= nil and type(bahamut.crafting.purchase) == 'function' then
            bahamut.crafting.purchase(player, npc, 1)
        end
    end

    callClientFunction(player, 'finishTalkTurn')

    player:endEvent()
end

return entity
