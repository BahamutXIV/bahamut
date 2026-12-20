-----------------------------------
-- NPC: Ferry Man Thantonocea
-- Actor Class ID: 1001291
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    local defaultSrt = getStaticActor('DftSrt')
    callClientFunction(player, 'delegateEvent', player, defaultSrt, 'defaultTalkWithPilot_001')
    player:endEvent()
end

return entity
