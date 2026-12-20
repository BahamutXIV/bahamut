-----------------------------------
-- NPC: Ryssfloh
-- Actor Class ID: 1000359
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Ryssfloh', false)
end

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Ryssfloh') then
        player:endEvent()
        return
    end

    local defaultSea = getStaticActor('DftSea')
    callClientFunction(player, 'delegateEvent', player, defaultSea, 'defaultTalkWithRyssfloh_001', 0)
    player:endEvent()
end

return entity
