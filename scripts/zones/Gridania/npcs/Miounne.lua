-----------------------------------
-- NPC: Miounne
-- Actor Class ID: 1000230
-----------------------------------

---@type BahamutActorScript
local entity = {}

bahamut.questDispatch.registerTopic(
    {
        actorClassId = bahamut.enpcClass.MIOUNNE,
        staticActor = 'Trl0g1',
        check = function() return true end,
        onTrigger = function(player) bahamut.cityGuides.talk(player, 'Miounne') end,
    })

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Miounne', false, true)
end

function entity.onEventStarted(player, npc)
    local smallTalk = bahamut.npc.defaultTalkTopic(player:getZoneId(), 'Miounne', false)

    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Miounne', smallTalk) then
        player:endEvent()
        return
    end

    bahamut.cityGuides.talk(player, 'Miounne')
    player:endEvent()
end

return entity
