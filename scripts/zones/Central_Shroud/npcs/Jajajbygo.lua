-----------------------------------
-- NPC: Jajajbygo
-- Actor Class ID: 1000669
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.npc.delegateTalk(player, 'DftFst', 'defaultTalkWithJajajbygo_001', 20)
    player:endEvent()
end

return entity
