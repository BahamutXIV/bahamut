-----------------------------------
-- NPC: Inn Uld Exitdoor Target
-- Actor Class ID: 1200336
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.teleport.exitInn(player, 'DftWil')
    player:endEvent()
end

return entity
