-----------------------------------
-- NPC: Inn Grid Exitdoor Target
-- Actor Class ID: 1200335
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.teleport.exitInn(player, 'DftFst')
    player:endEvent()
end

return entity
