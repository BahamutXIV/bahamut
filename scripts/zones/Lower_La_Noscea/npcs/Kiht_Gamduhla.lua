-----------------------------------
-- NPC: Kiht Gamduhla
-- Actor Class ID: 1000360
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local defaultSea = getStaticActor('DftSea')
    callClientFunction(player, 'delegateEvent', player, defaultSea, 'defaultTalkWithKihtgamduhla_001', 0)
    player:endEvent()
end

return entity
