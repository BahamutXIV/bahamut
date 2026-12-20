-----------------------------------
-- NPC: Pepeli
-- Actor Class ID: 1000670
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.npc.delegateTalk(player, 'DftFst', 'defaultTalkWithPepeli_001', 20)
    player:endEvent()
end

return entity
