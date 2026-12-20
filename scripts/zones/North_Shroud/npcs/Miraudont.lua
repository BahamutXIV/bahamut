-----------------------------------
-- NPC: Miraudont
-- Actor Class ID: 1000671
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.npc.delegateTalk(player, 'DftFst', 'defaultTalkWithMiraudont_001', nil, nil, nil)
    player:endEvent()
end

return entity
