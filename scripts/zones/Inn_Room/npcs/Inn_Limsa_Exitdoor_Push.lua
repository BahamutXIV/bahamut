-----------------------------------
-- NPC: Inn Limsa Exitdoor Push
-- Actor Class ID: 1090547
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.teleport.exitInn(player, 'DftSea')
    player:endEvent()
end

return entity
