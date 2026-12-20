-----------------------------------
-- NPC: Storm Sergeant Nolan
-- Actor Class ID: 1001697
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local defaultSea = getStaticActor('DftSea')
    callClientFunction(player, 'delegateEvent', player, defaultSea, 'defaultTalkWithKurtz_001')
    player:endEvent()
end

return entity
