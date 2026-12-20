-----------------------------------
-- Template: Populace Cutscene Player
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    -- xivl-client-scripts:docs/cutscene-replay-skip-contract.md, Inn replay selection:
    -- the client filters published completion keys and resolves each cutReplay row.
    callClientFunction(player, 'processClientTalkEvent')
    player:endEvent()
end

return entity
