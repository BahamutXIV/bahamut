-----------------------------------
-- NPC: Inn Grid Exitdoor Push
-- Actor Class ID: 1090548
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.teleport.exitInn(player, 'DftFst')
    player:endEvent()
end

return entity
