-----------------------------------
-- Guildleve ordered interaction content
-----------------------------------

local content = GuildleveContent:new {}

function content.onCreate(player, area, director)
    local guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil, 'Guildleve stages require their Director')
    local data = area:getGuildleveInteractionSources()
    assert(data ~= nil and
        type(data.interactionSources) == 'table' and #data.interactionSources > 0 and
        type(data.markers) == 'table' and #data.markers == 3,
        'Guildleve requires an ordered placement')
    local collection = data.interactionSources[1].itemId > 0
    bahamut.guildleve.seatOwner(player, director)
    for index, source in ipairs(data.interactionSources) do
        local marker = data.markers[source.markerIndex + 1]
        assert(source.stageIndex == index - 1 and marker ~= nil and
            (collection and source.itemId > 0 and source.quantity == 1 or
                not collection and source.itemId == 0 and source.quantity == 0),
            'Guildleve interaction source differs')
        assert(area:spawnActor(source.actorClassId, source.uniqueId,
            marker.x, marker.y, marker.z, 0) ~= nil, 'Guildleve interaction actor failed to spawn')
    end

    for _, marker in ipairs(data.markers) do
        assert(getWorldManager():spawnBattleNpcById(marker.anchorBattleNpcId, area) ~= nil,
            'Guildleve interaction anchor failed to spawn')
    end

    director:startContentGroup()
end

function content.onUpdate(player, area, director)
    local guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil, 'Guildleve stage update requires its Director')
    local state = guildleve:syncGuildleveInteraction()
    if state == 'completed' then
        sendSignal(bahamut.guildleve.completeSignal)
    elseif state == 'failed' then
        sendSignal(bahamut.guildleve.timeoutSignal)
    elseif state == 'active' then
        bahamut.guildleve.timeoutIfExpired(player, guildleve)
    end
end

content.onAbort = require('guildleves/content/Battlecraft').abort

return content
