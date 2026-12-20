-----------------------------------
-- Template: Guildleve Search Point
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if triggerName == 'talkDefault' or triggerName == 'pushCommand' then
        bahamut.guildleve.handlePointEvent(player, npc)
    end

    player:endEvent()
end

return entity
