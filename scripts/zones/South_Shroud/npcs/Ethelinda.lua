-----------------------------------
-- NPC: Ethelinda
-- Actor Class ID: 1001352
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local ownerZoneId = npc:getZoneId()
    local npcName = npc.actorName
    local smallTalk = bahamut.npc.defaultTalkTopic(ownerZoneId, npcName, true)
    bahamut.questDispatch.tryRouteEvent(player, npc, npcName, smallTalk)
    player:endEvent()
end

return entity
