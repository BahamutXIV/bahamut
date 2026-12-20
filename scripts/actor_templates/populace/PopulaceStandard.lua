-----------------------------------
-- Template: Populace Standard
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onSpawn = function(player, npc)
    if bahamut and bahamut.questDispatch then
        bahamut.questDispatch.applySpawnGraphic(
            player, npc, npc.actorName, false)
    end
end

entity.onEventStarted = function(player, npc)
    if npc.recordGuildleveInteraction then
        npc:recordGuildleveInteraction()
        player:endEvent()
        return
    end

    if bahamut and bahamut.guildleve and bahamut.guildleve.handleDeliveryEvent
        and bahamut.guildleve.handleDeliveryEvent(player) then
        return
    end

    if bahamut and bahamut.questDispatch
        and bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    local zoneId
    if npc.getZoneId then
        zoneId = npc:getZoneId()
    else
        zoneId = player.getZoneId and player:getZoneId() or nil
    end

    local self = bahamut.npc and bahamut.npc.lookup(zoneId, npc.actorName)
    if self then
        local talk = self.defaultTalk
        if talk and talk.args then
            callClientFunction(player, 'delegateEvent', player,
                getStaticActor(talk.actor), talk.eventName, unpack(talk.args))
        elseif talk then
            callClientFunction(
                player,
                'delegateEvent',
                player,
                getStaticActor(talk.actor),
                talk.eventName,
                nil, nil, nil)
        end

        player:endEvent()
        return
    end

    -- Most template-routed actors carry no zone default and no active section
    -- closing quietly is the retail behavior for an actor with nothing to say.
    player:endEvent()
end

entity.onEventUpdate = function(player, npc)
    if bahamut and bahamut.questDispatch then
        bahamut.questDispatch.tryRouteEventFinish(
            player, npc, npc.actorName, player:getEventName())
    end

    player:endEvent()
end

return entity
