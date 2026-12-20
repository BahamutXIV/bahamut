-----------------------------------
-- NPC: Pack Chocobo
-- Actor Class IDs: 1500229, 1500230
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local defaultWil = getStaticActor('DftWil')
    callClientFunction(player, 'delegateEvent', player, defaultWil, 'defaultTalkCaravanChocoboUld_001', nil, nil, nil)
    player:endEvent()
end

return entity
