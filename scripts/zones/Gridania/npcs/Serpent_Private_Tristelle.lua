-----------------------------------
-- NPC: Serpent Private Tristelle
-- Actor Class ID: 1002108
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local Spl = getStaticActor('Spl000')
    callClientFunction(player, 'delegateEvent', player, Spl, 'processEventMERLIE')
    player:endEvent()
end

return entity
