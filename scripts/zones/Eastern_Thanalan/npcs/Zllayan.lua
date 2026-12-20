-----------------------------------
-- NPC: Zllayan
-- Actor Class ID: 1000674
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local defaultWil = getStaticActor('DftWil')
    callClientFunction(player, 'delegateEvent', player, defaultWil, 'defaultTalkWithZllayan_001', nil, nil, nil)
    player:endEvent()
end

return entity
