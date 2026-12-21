-----------------------------------
-- Fieldcraft sources and circle anchors
-- Content route for regional Fieldcraft definitions.
-----------------------------------

local battle = require('guildleves/content/Battlecraft')
local fieldcraft = GuildleveContent:new {}

function fieldcraft.create(player, area, director, guildleveId, markerIds)
    local owner = player:getGuildleveDirector()
    assert(owner ~= nil and owner.guildleveId == guildleveId,
        'Fieldcraft sources belong to another Director')
    local data = getGuildleveData(guildleveId)
    assert(data ~= nil and data.gatheringSources ~= nil,
        'Fieldcraft requires its typed source placements')
    bahamut.guildleve.seatOwner(player, director)
    for index, source in ipairs(data.gatheringSources) do
        local actor = area:spawnActor(source.actorClassId,
            'guildleve_' .. guildleveId .. '_source_' .. index,
            source.x, source.y, source.z, 0)
        assert(actor ~= nil, 'Fieldcraft source failed to spawn')
        director:addMember(actor)
    end

    for _, markerId in ipairs(markerIds) do
        assert(getWorldManager():spawnBattleNpcById(markerId, area) ~= nil,
            'Fieldcraft circle anchor failed to spawn')
    end

    director:startContentGroup()
end

fieldcraft.update = battle.update
fieldcraft.abort = battle.abort

function fieldcraft.onCreate(player, area, director)
    local definition = battle.definitionFor(player)
    fieldcraft.create(player, area, director, definition.guildleveId, definition.markerIds)
end

function fieldcraft.onUpdate(player, area, director)
    fieldcraft.update(player, area, director, battle.definitionFor(player).guildleveId)
end

fieldcraft.onAbort = fieldcraft.abort

return fieldcraft
