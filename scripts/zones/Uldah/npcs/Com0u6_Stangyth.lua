-----------------------------------
-- NPC: Com0u6 Stangyth
-- Actor Class ID: 1500208
-- Know Your Enemy landing copy. The class template only plays eventIn, and the public
-- Stangyth script routes only under 'Stangyth' before airship boarding, so this copy
-- routes its own unique id.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Com0u6_Stangyth') then
        player:endEvent()
        return
    end

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, 'Com0u6_Stangyth', player:getEventName())
    player:endEvent()
end

return entity
