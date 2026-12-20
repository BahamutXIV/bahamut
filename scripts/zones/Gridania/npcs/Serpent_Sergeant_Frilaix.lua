-----------------------------------
-- NPC: Serpent Sergeant Frilaix
-- Actor Class ID: 1002107
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local Spl = getStaticActor('Spl000')
    callClientFunction(player, 'delegateEvent', player, Spl, 'processEventARISMONT')
    player:endEvent()
end

return entity
