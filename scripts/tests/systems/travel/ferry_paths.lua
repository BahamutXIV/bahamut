-----------------------------------
-- Spec: Ferry Paths
-----------------------------------

describe('ferry registration production paths', function()
    local function loadScript(path, additions)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))

        local env = {}
        env._G = env
        for _, name in ipairs({ 'pairs', 'ipairs', 'tostring', 'type', 'assert', 'pcall', 'error', 'string' }) do
            env[name] = _G[name]
        end

        for name, value in pairs(additions or {}) do
            env[name] = value
        end

        setfenv(chunk, env)
        return chunk(), env
    end

    local enums = { bahamut = {} }
    loadScript('scripts/enum/spawn.lua', enums)
    loadScript('scripts/enum/zone.lua', enums)
    loadScript('scripts/enum/message_type.lua', enums)
    enums = enums.bahamut

    local GERT = 1500004
    local SYLVIEL = 1500109
    local ENTRY_DOOR = 5900010
    local EXIT_DOOR = 5900012

    local function newCalls()
        return { topics = {}, ended = 0 }
    end

    -- Loads the ferry data and globals. Every world mutation lands in calls.
    local function loadFerryEnv(calls, overrides)
        local env =
        {
            bahamut =
            {
                ferry = {},
                spawn = enums.spawn,
                zone = enums.zone,
                questDispatch =
                {
                    registerTopic = function(spec) calls.topics[#calls.topics + 1] = spec end,
                    tryRouteEvent = function() return false end,
                },
                npc =
                {
                    defaultTalkTopic = function() return nil end,
                    runDefaultTalk = function() calls[#calls + 1] = { 'defaultTalk' } end,
                },
                guildleve = { handleDeliveryEvent = function() return false end },
            },
            getStaticActor = function(name) return { name = name } end,
            callClientFunction = function(_player, functionName)
                calls[#calls + 1] = { 'client', functionName }
                return calls.clientResult
            end,
            getWorldManager = function()
                return
                {
                    changeZone = function() calls[#calls + 1] = { 'changeZone' } end,
                    movePlayerInZone = function(_self, _player, x, y, z, rot, spawnType)
                        calls[#calls + 1] = { 'move', x, y, z, rot, spawnType }
                    end,
                }
            end,
        }
        for name, value in pairs(overrides or {}) do
            env.bahamut[name] = value
        end

        loadScript('scripts/data/ferry.lua', env)
        loadScript('scripts/globals/ferry.lua', env)
        return env
    end

    local function makePlayer(calls, options)
        local opts = options or {}
        return
        {
            endEvent = function() calls.ended = calls.ended + 1 end,
            getPrivateArea = function() return opts.privateArea end,
            getEventName = function() return opts.eventName or 'talkDefault' end,
            getZoneId = function() return opts.zoneId end,
            sendMessage = function(_self, channel, _sender, text)
                calls[#calls + 1] = { 'message', channel, text }
            end,
            ferryCommand = function(_self, op, classId)
                calls[#calls + 1] = { 'ferry', op, classId }
                return { status = opts.status or 'registered' }
            end,
        }
    end

    local function makeNpc(classId, zoneId, actorName)
        return
        {
            getActorClassId = function() return classId end,
            getZoneId = function() return zoneId end,
            actorName = actorName,
        }
    end

    local function loadNpc(path, calls, overrides)
        local env = loadFerryEnv(calls, overrides)
        return loadScript(path, env), env
    end

    it('shows the departing coast and then the destination coast on each ferry crossing', function()
        local entity, env = loadNpc('scripts/actor_templates/mapobj/MapObjShipRouteLand.lua', newCalls())
        local routes =
        {
            { GERT,    'Ferry_Departure_Limsa',    'Ferry_Arrival_Vesper_Bay' },
            { SYLVIEL, 'Ferry_Route_Nosceatothan', 'Ferry_Route_Thantonoscea' },
        }
        for _, route in ipairs(routes) do
            local attendant, departure, arrival = unpack(route)
            local deck = env.bahamut.ferry.routes[attendant].deck
            assert((deck[3] < 0) == (attendant == GERT))
            local function check(second, departureOffset, arrivalAnimation, arrivalOffset)
                local player = { getServerTime = function() return 600000 + second end }
                local count = 0
                for _, name in ipairs({ departure, arrival }) do
                    local npc = makeNpc(nil, env.bahamut.ferry.deckZone, name)
                    local expectedAnimation = name == arrival and arrivalAnimation or (departureOffset and 'fdot')
                    local expectedOffset = departureOffset
                    if name == arrival then
                        expectedOffset = arrivalOffset
                    end

                    local actorCalls = 0
                    npc.playBgAnimation = function(_self, animation, elapsed, plainFirst)
                        assert(animation == expectedAnimation and elapsed == expectedOffset)
                        assert(plainFirst == (expectedOffset and true or nil))
                        actorCalls = actorCalls + 1
                    end
                    entity.onSpawn(player, npc)
                    assert(actorCalls == (expectedAnimation and 1 or 0), 'unexpected coast count at second ' .. second .. ': ' .. name)
                    count = count + actorCalls
                end

                assert(count == (departureOffset and 2 or 1))
            end

            check(0, 240, 'set0')
            check(212, 28, 'set0')
            check(239, 1, 'set0')
            check(240, nil, 'set0')
            check(300, nil, 'set0')
            check(359, nil, 'set0')
            check(360, nil, 'fdin', 0)
            check(510, nil, 'fdin', 150)
            check(539, nil, 'fdin', 179)
        end
    end)

    it('registers from Gert and Sylviel without changing zone or sending a scene', function()
        for _, classId in ipairs({ GERT, SYLVIEL }) do
            local calls = newCalls()
            local env = loadFerryEnv(calls)
            env.bahamut.ferry.board(makePlayer(calls), makeNpc(classId, 0))
            assert(#calls == 1 and calls[1][1] == 'ferry' and calls[1][2] == 'register' and calls[1][3] == classId)
            assert(calls.ended == 1)
        end
    end)

    it('ends the event without registering for an unrouted NPC', function()
        local calls = newCalls()
        local env = loadFerryEnv(calls)
        env.bahamut.ferry.board(makePlayer(calls), makeNpc(1001291, 0))
        assert(#calls == 0 and calls.ended == 1)
    end)

    it('offers boarding as a topic on Gert and Sylviel only outside a private area', function()
        for _, case in ipairs(
            {
                { 'scripts/zones/Limsa_Lominsa/npcs/Gert.lua',       GERT },
                { 'scripts/zones/Western_Thanalan/npcs/Sylviel.lua', SYLVIEL },
            }) do
            local calls = newCalls()
            local _, env = loadNpc(case[1], calls)
            local topics = calls.topics
            assert(#topics == 1 and topics[1].actorClassId == case[2] and topics[1].staticActor == 'DftSrt')
            assert(env.bahamut.ferry.routes[case[2]] ~= nil)
            assert(topics[1].check({ getPrivateArea = function() return nil end }) == true)
            assert(topics[1].check({ getPrivateArea = function() return 'PrivateAreaMasterPast' end }) == false)
        end
    end)

    it('keeps small talk for a staged Gert and ends the event', function()
        local calls = newCalls()
        local entity = loadNpc('scripts/zones/Limsa_Lominsa/npcs/Gert.lua', calls)
        local player = makePlayer(calls, { privateArea = 'PrivateAreaMasterPast' })
        entity.onEventStarted(player, makeNpc(GERT, 230, 'Gert'))
        assert(#calls == 1 and calls[1][1] == 'defaultTalk' and calls.ended == 1)
    end)

    it('answers the departure notice event without the menu', function()
        local calls = newCalls()
        local entity = loadNpc('scripts/zones/Limsa_Lominsa/npcs/Gert.lua', calls,
            {
                questDispatch =
                {
                    registerTopic = function() end,
                    tryRouteEvent = function() error('the departure notice must not reach quest routing') end,
                },
            })
        local player = makePlayer(calls, { eventName = 'ferryTravel' })
        player.ferryCommand = function() error('the departure notice must not register') end
        entity.onEventStarted(player, makeNpc(GERT, 230, 'Gert'))
        assert(calls.ended == 1 and #calls == 0)
    end)

    local function useDoor(zoneId, doorClass, options)
        local calls = newCalls()
        calls.clientResult = options.confirm
        local entity, env = loadNpc('scripts/actor_templates/mapobj/MapObjPortDoor.lua', calls)
        entity.onEventStarted(makePlayer(calls, options), makeNpc(doorClass, zoneId), '')
        return calls, env.bahamut.ferry
    end

    it('registers from the entry door of each dock when the client confirms', function()
        for _, case in ipairs({ { 230, GERT }, { 172, SYLVIEL } }) do
            local calls = useDoor(case[1], ENTRY_DOOR, { confirm = true })
            assert(#calls == 2 and calls[1][2] == 'eventIn')
            assert(calls[2][1] == 'ferry' and calls[2][2] == 'register' and calls[2][3] == case[2])
            assert(calls.ended == 1)
        end
    end)

    it('does not register from the entry door when declined, staged or on the deck', function()
        for _, case in ipairs(
            {
                { 230,                           { confirm = false } },
                { 230,                           { confirm = true, privateArea = 'PrivateAreaMasterPast' } },
                { enums.zone.STRAIT_OF_MERLTHOR, { confirm = true } },
            }) do
            local calls = useDoor(case[1], ENTRY_DOOR, case[2])
            for _, call in ipairs(calls) do
                assert(call[1] ~= 'ferry', 'no registration expected')
            end

            assert(calls.ended == 1)
        end
    end)

    it('cancels and steps out through the exit door of each dock', function()
        for _, case in ipairs({ { 230, GERT }, { 172, SYLVIEL } }) do
            local calls, ferry = useDoor(case[1], EXIT_DOOR, { confirm = true })
            local exit = ferry.exits[case[1]]
            assert(#calls == 3 and calls[1][2] == 'eventOut')
            assert(calls[2][1] == 'ferry' and calls[2][2] == 'cancel' and calls[2][3] == case[2])
            -- The step out is an NPC warp, type 10.
            assert(calls[3][1] == 'move' and calls[3][2] == exit[1] and calls[3][3] == exit[2] and
                calls[3][4] == exit[3] and calls[3][5] == exit[4] and calls[3][6] == 10)
            assert(calls.ended == 1)
        end
    end)

    it('does nothing at the exit door when the client declines', function()
        local calls = useDoor(230, EXIT_DOOR, { confirm = false })
        assert(#calls == 1 and calls[1][2] == 'eventOut' and calls.ended == 1)
    end)

    it('leaves the ship through the deck exit door without moving', function()
        local calls = useDoor(enums.zone.STRAIT_OF_MERLTHOR, EXIT_DOOR, { confirm = true })
        assert(#calls == 2 and calls[2][1] == 'ferry' and calls[2][2] == 'leave')
        assert(calls.ended == 1)
    end)

    it('ends the event at a door of another class', function()
        local calls = useDoor(230, 5900011, { confirm = true })
        assert(#calls == 0 and calls.ended == 1)
    end)

    local function talkToLorhzant(options)
        local calls = newCalls()
        local smallTalk =
        {
            staticActor = 'DftSea',
            onTrigger = function() calls[#calls + 1] = { 'smallTalk' } end,
        }
        local entity, env = loadNpc('scripts/zones/Limsa_Lominsa/npcs/Lorhzant.lua', calls,
            {
                npc =
                {
                    defaultTalkTopic = function() return smallTalk end,
                    runDefaultTalk = function() calls[#calls + 1] = { 'defaultTalk' } end,
                },
                questDispatch =
                {
                    registerTopic = function() end,
                    tryRouteEvent = function(player, _npc, _name, topic)
                        if options.quest then
                            calls[#calls + 1] = { 'quest' }
                            return true
                        end

                        if topic ~= nil then
                            topic.onTrigger(player)
                        end

                        return topic ~= nil
                    end,
                },
            })
        entity.onEventStarted(makePlayer(calls, options), makeNpc(1500005, 230, 'Lorhzant'))
        return calls, env.bahamut.ferry
    end

    it('walks a passenger out of the docks after Lorhzant small talk in the public area', function()
        local calls, ferry = talkToLorhzant({})
        local exit = ferry.lorhzantExit
        assert(#calls == 2 and calls[1][1] == 'smallTalk')
        assert(calls[2][1] == 'move' and calls[2][2] == exit[1] and calls[2][3] == exit[2] and
            calls[2][4] == exit[3] and calls[2][5] == exit[4] and calls[2][6] == 10)
        assert(calls.ended == 1)
    end)

    it('does not move a passenger when a quest answers Lorhzant or the area is private', function()
        local calls = talkToLorhzant({ quest = true })
        assert(#calls == 1 and calls[1][1] == 'quest' and calls.ended == 1)

        calls = talkToLorhzant({ privateArea = 'PrivateAreaMasterPast' })
        for _, call in ipairs(calls) do
            assert(call[1] ~= 'move' and call[1] ~= 'smallTalk')
        end

        assert(calls.ended == 1)
    end)

    local function runFerryCommand(options)
        local calls = newCalls()
        local env = loadFerryEnv(calls, { messageType = enums.messageType })
        loadScript('scripts/globals/gm_commands.lua', env)
        local command = loadScript('scripts/commands/gm/ferry.lua', env)
        command.onTrigger(makePlayer(calls, options))
        return calls
    end

    it('sends a GM departure for the dock the caller stands on', function()
        for _, case in ipairs({ { 230, GERT }, { 172, SYLVIEL } }) do
            local calls = runFerryCommand({ zoneId = case[1], status = 'departing' })
            assert(#calls == 2 and calls[1][1] == 'ferry' and calls[1][2] == 'depart' and calls[1][3] == case[2])
            assert(calls[2][1] == 'message' and calls[2][2] == enums.messageType.SYSTEM)
        end
    end)

    it('refuses a GM departure off a dock or when the crossing refuses it', function()
        local calls = runFerryCommand({ zoneId = enums.zone.STRAIT_OF_MERLTHOR })
        assert(#calls == 1 and calls[1][1] == 'message' and calls[1][2] == enums.messageType.SYSTEM_ERROR)

        calls = runFerryCommand({ zoneId = 230, status = 'refused' })
        assert(#calls == 2 and calls[1][2] == 'depart')
        assert(calls[2][1] == 'message' and calls[2][2] == enums.messageType.SYSTEM_ERROR)
    end)
end)
