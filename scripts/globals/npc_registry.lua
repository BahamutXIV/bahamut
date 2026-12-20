-----------------------------------
-- NPC Registry
-- Zone-scoped NPC entity registry: lookup by folded actor name, per-source
-- registration/clear for hot reload, and declarative zone-default talk
-- wiring.
-----------------------------------

bahamut = bahamut or {}
bahamut.npc = bahamut.npc or {}
bahamut.npc._byZoneId = bahamut.npc._byZoneId or {}

function bahamut.npc.foldActorName(actorName)
    assert(type(actorName) == 'string', 'NPC actor name must be a string')
    return string.gsub(string.lower(actorName), '%-', '_')
end

-- Doubles whose actor class differs from the public twin's, so no shared talk.
local classDiffersFromTwin = { etc5g1_nicoliaux = true, com0u6_violenne = true }

function bahamut.npc.lookup(zoneId, actorName)
    if zoneId == nil or actorName == nil then
        return nil
    end

    local foldedName = bahamut.npc.foldActorName(actorName)
    local byNpc = bahamut.npc._byZoneId[zoneId]
    if byNpc == nil then
        return nil
    end

    -- A quest-private double (Man0g0_Anene) shares its public twin's class and
    -- so its default talk, unless the double is registered under its own name.
    local entry = byNpc[foldedName]
    if entry == nil then
        local twin = string.match(actorName, '^%u%l%l%d%w%d_(.+)$')
        if twin ~= nil and not classDiffersFromTwin[foldedName] then
            entry = byNpc[bahamut.npc.foldActorName(twin)]
        end
    end

    return entry
end

-- Delegates a default-talk event to a zone default actor. Extra arguments pass
-- through to the client call unchanged.
function bahamut.npc.delegateTalk(player, staticActorName, eventName, ...)
    callClientFunction(player, 'delegateEvent', player,
        getStaticActor(staticActorName), eventName, ...)
end

-- Delegates the default talk registered for an NPC; does nothing without one.
function bahamut.npc.runDefaultTalk(player, zoneId, actorName)
    local definition = bahamut.npc.lookup(zoneId, actorName)
    local default = definition and definition.defaultTalk
    if default ~= nil then
        bahamut.npc.delegateTalk(player, default.actor, default.eventName, nil, nil, nil)
    end
end

-- Builds the quest-dispatch topic for an NPC's registered default talk, or nil
-- without one. The topic yields to a changed registration; checkActor also ties
-- it to the live NPC's zone and name.
function bahamut.npc.defaultTalkTopic(zoneId, actorName, checkActor)
    local definition = bahamut.npc.lookup(zoneId, actorName)
    local default = definition and definition.defaultTalk
    if default == nil then
        return nil
    end

    return
    {
        staticActor = default.actor,
        check = function(_, liveNpc)
            if checkActor and (liveNpc:getZoneId() ~= zoneId or liveNpc.actorName ~= actorName) then
                return false
            end

            local current = bahamut.npc.lookup(zoneId, actorName)
            return current ~= nil and current.defaultTalk == default
        end,
        onTrigger = function(currentPlayer)
            bahamut.npc.delegateTalk(currentPlayer, default.actor, default.eventName, nil, nil, nil)
        end,
    }
end

function bahamut.npc.register(zoneId, actorName, entity)
    assert(type(zoneId) == 'number', 'NPC zone id must be numeric')
    assert(type(actorName) == 'string' and actorName ~= '',
        'NPC actor name must be a non-empty string')
    assert(type(entity) == 'table', 'NPC entity must be a table')
    entity._source = bahamut._currentLoadingFile

    local foldedName = bahamut.npc.foldActorName(actorName)
    local byNpc = bahamut.npc._byZoneId[zoneId]
    if not byNpc then
        byNpc = {}
        bahamut.npc._byZoneId[zoneId] = byNpc
    end

    assert(byNpc[foldedName] == nil,
        'duplicate NPC default for zone ' .. tostring(zoneId) ..
        ' and canonical name ' .. foldedName)
    byNpc[foldedName] = entity
end

local function clearMatching(sourcePath, zoneOnlyPrefix)
    local removed = 0
    for zoneId, byNpc in pairs(bahamut.npc._byZoneId) do
        for foldedName, entity in pairs(byNpc) do
            local source = entity._source
            if (sourcePath ~= nil and source == sourcePath) or
                (zoneOnlyPrefix and source and
                    string.sub(source, 1, #zoneOnlyPrefix) == zoneOnlyPrefix) then
                byNpc[foldedName] = nil
                removed = removed + 1
            end
        end

        local hasEntries = false
        for _ in pairs(byNpc) do
            hasEntries = true
            break
        end

        if not hasEntries then
            bahamut.npc._byZoneId[zoneId] = nil
        end
    end

    return removed
end

function bahamut.npc.clearFromSource(sourcePath)
    return clearMatching(sourcePath, nil)
end

function bahamut.npc.clearZoneEntries(zoneName)
    local prefix = 'scripts/zones/' .. zoneName .. '/'
    return clearMatching(nil, prefix)
end

function bahamut.npc.loadZoneDefaults(defaults)
    assert(type(defaults) == 'table', 'zone defaults require a table')
    assert(type(defaults.zoneIds) == 'table',
        'zone defaults require zoneIds = { bahamut.zone values }')
    local zoneActor = defaults.actor
    for _, zoneId in ipairs(defaults.zoneIds) do
        assert(type(zoneId) == 'number', 'zone defaults zoneIds must be numeric')
        for name, entry in pairs(defaults.talk or {}) do
            local actor
            local eventName
            local args
            if type(entry) == 'string' then
                actor = zoneActor
                eventName = entry
            elseif type(entry) == 'table' then
                actor = entry.actor or zoneActor
                eventName = entry.eventName
                args = entry.args
            end

            if actor and eventName then
                bahamut.npc.register(zoneId, name,
                    {
                        defaultTalk =
                        {
                            actor = actor,
                            eventName = eventName,
                            args = args,
                        },
                    })
            end
        end
    end
end
