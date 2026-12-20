-----------------------------------
-- NPC: Solelle
-- Actor Class ID: 1000362
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local defaultSea = getStaticActor('DftSea')
    callClientFunction(player, 'delegateEvent', player, defaultSea, 'defaultTalkWithSolelle_001', 0)
    player:endEvent()
end

return entity
