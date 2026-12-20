-----------------------------------
-- NPC: Vkorolon MasterPast 2
-- Actor Class ID: 1000458
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    local defaultFst = getStaticActor('DftFst')
    callClientFunction(player, 'delegateEvent', player, defaultFst, 'defaultTalkWithVkorolon_001')
    player:endEvent()
end

return entity
