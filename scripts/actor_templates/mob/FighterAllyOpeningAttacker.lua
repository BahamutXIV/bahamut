-----------------------------------
-- Template: Fighter Ally Opening Attacker
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return true, true, 10, 0, 1, true, false, false, false, false, false, false, false, 0
end

-- An ally spawned into a content area reaches quest Lua only through this
-- hook; the engine resolves its script from the content roster.
entity.onEventStarted = function(player, npc)
    if bahamut and bahamut.questDispatch
        and bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
