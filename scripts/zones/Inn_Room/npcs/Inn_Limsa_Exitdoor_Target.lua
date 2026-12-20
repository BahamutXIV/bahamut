-----------------------------------
-- NPC: Inn Limsa Exitdoor Target
-- Actor Class ID: 1200334
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.teleport.exitInn(player, 'DftSea')
    player:endEvent()
end

return entity
