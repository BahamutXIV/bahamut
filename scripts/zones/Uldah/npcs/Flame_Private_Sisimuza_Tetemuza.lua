-----------------------------------
-- NPC: Flame Private Sisimuza Tetemuza
-- Actor Class ID: 1002112
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local Spl = getStaticActor('Spl000')
    callClientFunction(player, 'delegateEvent', player, Spl, 'processEventSISIMUZA')
    player:endEvent()
end

return entity
