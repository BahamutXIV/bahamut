-----------------------------------
-- NPC: Flame Sergeant Mimio Mio
-- Actor Class ID: 1002111
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local Spl = getStaticActor('Spl000')
    callClientFunction(player, 'delegateEvent', player, Spl, 'processEventMIMIO')
    player:endEvent()
end

return entity
