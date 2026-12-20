-----------------------------------
-- NPC: Stangyth
-- Actor Class ID: 1500208
-- Ul'dah airship boarding attendant.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    if player:getEventName() == bahamut.airship.sceneEventName then
        player:endEvent()
        return
    end

    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Stangyth') then
        player:endEvent()
        return
    end

    bahamut.airship.handleEntry(player, npc)
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, 'Stangyth', player:getEventName())
    player:endEvent()
end

return entity
