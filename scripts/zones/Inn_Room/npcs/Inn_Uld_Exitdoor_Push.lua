-----------------------------------
-- NPC: Inn Uld Exitdoor Push
-- Actor Class ID: 1090549
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.teleport.exitInn(player, 'DftWil')
    player:endEvent()
end

return entity
