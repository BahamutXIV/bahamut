-----------------------------------
-- NPC: Man0u1 Flhaminn Teach
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc, triggerName)
    local routeName = npc.actorName or 'Man0u1_Flhaminn_Teach'

    -- She is the emote-teaching target, so only a talk or an emote reaches her
    -- quest routes; template resolution alone does not check the trigger.
    if triggerName ~= 'talkDefault' and
        string.sub(triggerName or '', 1, 12) ~= 'emoteDefault' then
        player:endEvent()
        return
    end

    if bahamut.questDispatch.tryRouteEvent(player, npc, routeName) then
        player:endEvent()
        return
    end

    player:endEvent()
end

function entity.onEventUpdate(player, npc)
    bahamut.questDispatch.tryRouteEventFinish(
        player, npc, npc.actorName or 'Man0u1_Flhaminn_Teach', player:getEventName())
    player:endEvent()
end

return entity
