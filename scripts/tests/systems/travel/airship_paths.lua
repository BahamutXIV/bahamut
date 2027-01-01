-----------------------------------
-- Spec: Airship Paths
-----------------------------------

describe('airship attendant production paths', function()
    local function loadScript(path, additions)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print', 'assert',
                'setmetatable', 'getmetatable', 'unpack', 'pcall', 'error',
            }) do
            env[name] = _G[name]
        end

        for name, value in pairs(additions or {}) do
            env[name] = value
        end

        setfenv(chunk, env)
        return chunk(), env
    end

    local enums = { bahamut = {} }
    for _, path in ipairs(
        {
            'scripts/enum/game_message.lua',
            'scripts/enum/initial_town.lua',
            'scripts/enum/inventory_location.lua',
            'scripts/enum/item.lua',
            'scripts/enum/message_type.lua',
            'scripts/enum/spawn.lua',
            'scripts/enum/zone.lua',
        }) do
        loadScript(path, enums)
    end

    enums = enums.bahamut
    local function airshipEnv(overrides)
        local bahamutTable =
        {
            airship = {},
            gameMessage = enums.gameMessage,
            initialTown = enums.initialTown,
            inventoryLocation = enums.inventoryLocation,
            item = enums.item,
            messageType = enums.messageType,
            spawn = enums.spawn,
            zone = enums.zone,
        }
        local env =
        {
            bahamut = bahamutTable,
            getStaticActor = function(_name) return nil end,
        }
        for name, value in pairs(overrides or {}) do
            env[name] = value
        end

        return env, bahamutTable
    end

    local function loadAirship(overrides)
        local env = airshipEnv(overrides)
        loadScript('scripts/data/airship.lua', env)
        loadScript('scripts/globals/airship.lua', env)
        return env.bahamut.airship
    end

    it('preserves the authored schedule', function()
        local airship = loadAirship()
        assert(airship.schedule.cycleSeconds == 300)
        assert(airship.schedule.departureSecond == 150)
        assert(airship.schedule.boardingCutoffSecond == 135)
    end)

    local attendantActorClass = loadAirship().attendantActorClass

    local function makePlayer(options)
        local opts = options or {}
        local calls = { removed = {}, messages = {}, ended = 0 }
        local state = { gil = opts.gil or 0, tickets = opts.tickets or {} }
        local player =
        {
            getItemPackage = function(_self, packageId)
                if packageId == enums.inventoryLocation.CURRENCY then
                    return
                    {
                        getItemCount = function(_package, itemId)
                            assert(itemId == enums.item.GIL, 'fare check should read the Gil item')
                            return state.gil
                        end,
                        removeItem = function(_package, itemId, quantity)
                            calls.removed[#calls.removed + 1] = { itemId, quantity }
                            state.gil = state.gil - quantity
                            if opts.onRemove ~= nil then
                                opts.onRemove(itemId, quantity)
                            end
                        end,
                    }
                end

                return
                {
                    hasItem = function(_package, itemId)
                        return state.tickets[itemId] == true
                    end,
                    removeItem = function(_package, itemId, quantity)
                        calls.removed[#calls.removed + 1] = { itemId, quantity }
                        state.tickets[itemId] = nil
                        if opts.onRemove ~= nil then
                            opts.onRemove(itemId, quantity)
                        end
                    end,
                }
            end,
            sendGameMessage = function(_self, ...)
                calls.messages[#calls.messages + 1] = { ... }
            end,
            endEvent = function()
                calls.ended = calls.ended + 1
            end,
            getEventName = function()
                return opts.eventName or 'talkDefault'
            end,
        }
        return player, calls, state
    end

    local function makeNpc(classId)
        return { getActorClassId = function() return classId end }
    end

    it('maps six directed legs across the three landings', function()
        local airship = loadAirship()

        assert(airship.getRoute(makeNpc(attendantActorClass.FAEZBROES),
                enums.initialTown.GRIDANIA).zone == enums.zone.GRIDANIA,
            'Faezbroes should route to Gridania')
        assert(airship.getRoute(makeNpc(attendantActorClass.FAEZBROES),
                enums.initialTown.ULDAH).zone == enums.zone.ULDAH_209,
            'Faezbroes should route to Ul\'dah')
        assert(airship.getRoute(makeNpc(attendantActorClass.LIONNELLAIS),
                enums.initialTown.LIMSA_LOMINSA).zone == enums.zone.LIMSA_LOMINSA,
            'Lionnellais should route to Limsa Lominsa')
        assert(airship.getRoute(makeNpc(attendantActorClass.LIONNELLAIS),
                enums.initialTown.ULDAH).zone == enums.zone.ULDAH_209,
            'Lionnellais should route to Ul\'dah')
        assert(airship.getRoute(makeNpc(attendantActorClass.STANGYTH),
                enums.initialTown.LIMSA_LOMINSA).zone == enums.zone.LIMSA_LOMINSA,
            'Stangyth should route to Limsa Lominsa')
        assert(airship.getRoute(makeNpc(attendantActorClass.STANGYTH),
                enums.initialTown.GRIDANIA).zone == enums.zone.GRIDANIA,
            'Stangyth should route to Gridania')

        assert(airship.getRoute(makeNpc(attendantActorClass.FAEZBROES),
                enums.initialTown.LIMSA_LOMINSA) == nil,
            'an attendant should offer no leg to its own city')
        assert(airship.getRoute(makeNpc(attendantActorClass.LIONNELLAIS),
                enums.initialTown.GRIDANIA) == nil,
            'an attendant should offer no leg to its own city')
        assert(airship.getRoute(makeNpc(attendantActorClass.STANGYTH),
                enums.initialTown.ULDAH) == nil,
            'an attendant should offer no leg to its own city')
        assert(airship.getRoute(makeNpc(0),
                enums.initialTown.LIMSA_LOMINSA) == nil,
            'an unrelated NPC should offer no airship leg')
    end)

    it('lands arrivals at the public-side city exits', function()
        local airship = loadAirship()

        local gridania = airship.getRoute(
            makeNpc(attendantActorClass.FAEZBROES), enums.initialTown.GRIDANIA)
        local gridaniaExit = airship.exits[gridania.zone]
        assert(gridaniaExit.x == 67.685 and gridaniaExit.y == -7.000 and gridaniaExit.z == -1204.824,
            'Gridania arrivals should use the landing exit')
        local uldah = airship.getRoute(
            makeNpc(attendantActorClass.FAEZBROES), enums.initialTown.ULDAH)
        local uldahExit = airship.exits[uldah.zone]
        assert(uldah.zone == enums.zone.ULDAH_209 and uldahExit.x == -119.067 and uldahExit.y == 271.200,
            'Ul\'dah arrivals should use the city landing exit')
    end)

    it('boards each origin city at its own waiting position', function()
        local airship = loadAirship()
        local limsa = airship.boarding[enums.zone.LIMSA_LOMINSA]
        assert(limsa.x == -472.0 and limsa.y == 92.0 and limsa.z == 194.0 and limsa.rot == -0.3,
            'Limsa Lominsa boarding should use its waiting position')
        local gridania = airship.boarding[enums.zone.GRIDANIA]
        assert(gridania.x == 54.5 and gridania.y == -7.0 and gridania.z == -1199.0 and gridania.rot == 0.0,
            'Gridania boarding should use its waiting position')
        local uldah = airship.boarding[enums.zone.ULDAH_209]
        assert(uldah.x == -126.0 and uldah.y == 271.2 and uldah.z == 156.3 and uldah.rot == -1.3,
            "Ul'dah boarding should use its waiting position")
    end)

    it('passes all six menu rows to the scoped native owner', function()
        local rows =
        {
            { attendantActorClass.FAEZBROES,   enums.initialTown.GRIDANIA },
            { attendantActorClass.FAEZBROES,   enums.initialTown.ULDAH },
            { attendantActorClass.LIONNELLAIS, enums.initialTown.LIMSA_LOMINSA },
            { attendantActorClass.LIONNELLAIS, enums.initialTown.ULDAH },
            { attendantActorClass.STANGYTH,    enums.initialTown.LIMSA_LOMINSA },
            { attendantActorClass.STANGYTH,    enums.initialTown.GRIDANIA },
        }
        for _, row in ipairs(rows) do
            local requests = {}
            local airship = loadAirship(
                {
                    callClientFunction = function(_player, name, _actor, ticket, money, fare)
                        assert(name == 'eventIn', 'only the menu runs in the coroutine')
                        assert(ticket == false and money == nil and fare == 2600)
                        return row[2]
                    end,
                })
            local player, calls = makePlayer({ gil = 9000 })
            player.airshipCommand = function(_self, operation, classId, choice)
                requests[#requests + 1] = { operation, classId, choice }
                if operation == 'quote' then
                    return { status = 'quoted', ticketState = false, fare = 2600 }
                end

                return { status = 'booked' }
            end
            airship.handleEntry(player, makeNpc(row[1]))
            assert(#requests == 2)
            assert(requests[1][1] == 'quote' and requests[1][2] == row[1] and requests[1][3] == 0)
            assert(requests[2][1] == 'book' and requests[2][2] == row[1] and requests[2][3] == row[2])
            assert(#calls.removed == 0, 'Lua cannot debit payment')
            assert(calls.ended == 1)
        end
    end)

    it('preserves native ticket and insufficient-funds presentation', function()
        for _, ticketState in ipairs({ true, false, 'nil' }) do
            local airship = loadAirship(
                {
                    callClientFunction = function(_player, name, _actor, ticket, money, fare)
                        assert(name == 'eventIn' and money == nil and fare == 2500)
                        if ticketState == 'nil' then
                            assert(ticket == nil)
                        else
                            assert(ticket == ticketState)
                        end

                        return nil
                    end,
                })
            local player, calls = makePlayer()
            player.airshipCommand = function(_self, operation)
                if operation == 'quote' then
                    local quote = { status = 'quoted', fare = 2500 }
                    if ticketState ~= 'nil' then
                        quote.ticketState = ticketState
                    end

                    return quote
                end

                error('a dismissed menu must not issue another native command')
            end
            airship.handleEntry(player, makeNpc(attendantActorClass.FAEZBROES))
            assert(calls.ended == 1 and #calls.removed == 0)
        end
    end)

    it('leaves waiting and unknown bookings with the native owner', function()
        for _, status in ipairs({ 'waiting', 'held', 'refused' }) do
            local airship = loadAirship(
                {
                    callClientFunction = function() error('must not reopen a paid menu') end,
                })
            local player, calls = makePlayer()
            local commands = 0
            player.airshipCommand = function(_self, operation)
                commands = commands + 1
                assert(operation == 'quote')
                return { status = status }
            end
            airship.handleEntry(player, makeNpc(attendantActorClass.FAEZBROES))
            assert(commands == 1 and calls.ended == 1 and #calls.removed == 0)
        end
    end)

    it('refuses stale choices before calling Book', function()
        for _, choice in ipairs({ 0, 1, 4, 255 }) do
            local airship = loadAirship({ callClientFunction = function() return choice end })
            local player, calls = makePlayer()
            player.airshipCommand = function(_self, operation)
                assert(operation == 'quote')
                return { status = 'quoted', fare = 2500, ticketState = false }
            end
            airship.handleEntry(player, makeNpc(attendantActorClass.FAEZBROES))
            assert(calls.ended == 1 and #calls.removed == 0)
        end
    end)

    it('never falls through to payment or zoning on a refused or held Book', function()
        for _, status in ipairs({ 'refused', 'held' }) do
            local refusals = 0
            local airship = loadAirship(
                {
                    callClientFunction = function(_player, name)
                        if name == 'eventNG' then
                            refusals = refusals + 1
                            return
                        end

                        assert(name == 'eventIn')
                        return enums.initialTown.ULDAH
                    end,
                    getWorldMaster = function() return {} end,
                    getWorldManager = function() error('native continuation owns travel') end,
                    getStaticActor = function() error('native continuation owns scenes') end,
                })
            local player, calls = makePlayer()
            local books = 0
            player.airshipCommand = function(_self, operation)
                if operation == 'quote' then
                    return { status = 'quoted', fare = 2500, ticketState = false }
                end

                assert(operation == 'book')
                books = books + 1
                return { status = status }
            end
            airship.handleEntry(player, makeNpc(attendantActorClass.FAEZBROES))
            assert(books == 1 and calls.ended == 1 and #calls.removed == 0)
            assert(refusals == (status == 'refused' and 1 or 0))
            assert(#calls.messages == 0)
        end
    end)

    it('keeps the existing confirmed landing exit movement', function()
        local moves = {}
        local airship = loadAirship(
            {
                callClientFunction = function(_player, name, _actor, choice)
                    assert(name == 'eventOut' and choice == 30010)
                    return true
                end,
                getWorldManager = function()
                    return
                    {
                        movePlayerInZone = function(_self, _player, ...)
                            moves[#moves + 1] = { ... }
                        end,
                    }
                end,
            })
        local player, calls = makePlayer()
        airship.handleExit(player, enums.zone.GRIDANIA)
        assert(#moves == 1 and moves[1][1] == 67.685 and moves[1][3] == -1204.824)
        assert(calls.ended == 1)
    end)

    it('answers the flight notice event without opening the booking menu', function()
        local env = airshipEnv()
        env.bahamut.questDispatch =
        {
            tryRouteEvent = function() error('the flight notice must not reach quest routing') end,
        }
        loadScript('scripts/data/airship.lua', env)
        loadScript('scripts/globals/airship.lua', env)
        local airship = env.bahamut.airship
        assert(airship.sceneEventName == 'airshipTravel')
        local npcs =
        {
            { 'scripts/zones/Gridania/npcs/Lionnellais.lua',    attendantActorClass.LIONNELLAIS },
            { 'scripts/zones/Uldah/npcs/Stangyth.lua',          attendantActorClass.STANGYTH },
            { 'scripts/zones/Limsa_Lominsa/npcs/Faezbroes.lua', attendantActorClass.FAEZBROES },
        }
        for _, row in ipairs(npcs) do
            local entity = loadScript(row[1], env)
            local player, calls = makePlayer({ eventName = 'airshipTravel' })
            player.airshipCommand = function() error('the flight notice must not quote or book') end
            entity.onEventStarted(player, makeNpc(row[2]))
            assert(calls.ended == 1, row[1] .. ' should end the notice event')
        end
    end)

    local dockCycle = 300

    local function loadDockPort(actorName, serverTime)
        local env = airshipEnv()
        loadScript('scripts/data/airship.lua', env)
        loadScript('scripts/globals/airship.lua', env)
        loadScript('scripts/data/ferry.lua', env)
        loadScript('scripts/globals/ferry.lua', env)
        local entity = loadScript('scripts/actor_templates/mapobj/MapObjShipPort.lua', env)
        local played = {}
        local npc =
        {
            actorName = actorName,
            playBgAnimation = function(_self, name)
                played[#played + 1] = name
            end,
        }
        local player, calls = makePlayer()
        player.getServerTime = function() return serverTime end
        return entity, player, npc, played, calls
    end

    it('plays the dock arrival and departure animations inside their windows', function()
        local expected =
        {
            { 109, nil },
            { 110, 'stt0' },
            { 129, 'stt0' },
            { 130, nil },
            { 139, nil },
            { 140, 'end0' },
            { 159, 'end0' },
            { 160, nil },
            { 0,   nil },
        }
        for _, row in ipairs(expected) do
            for _, cycle in ipairs({ 0, 5000003 }) do
                local entity, player, npc, played = loadDockPort('Gridania_Shipport', cycle * dockCycle + row[1])
                entity.onSpawn(player, npc)
                assert(#played == (row[2] and 1 or 0) and played[1] == row[2],
                    'second ' .. row[1] .. ' should play ' .. tostring(row[2]))
            end
        end
    end)

    it('animates only the dock ship ports and answers the dock event', function()
        for _, name in ipairs({ 'Limsa_Airship_Shipport', 'Gridania_Shipport', 'Uldah_Mapshipport_1' }) do
            local entity, player, npc, played, calls = loadDockPort(name, 120)
            entity.onEventStarted(player, npc, '')
            assert(played[1] == 'stt0' and #played == 1, name .. ' should replay its current dock animation')
            assert(calls.ended == 1, name .. ' should end the event')
        end

        local entity, player, npc, played = loadDockPort('Gridania_Shipport2', 120)
        entity.onSpawn(player, npc)
        assert(#played == 0, 'Gridania_Shipport2 is not a city dock')
    end)

    it('plays the ferry dock ship spot in the first half and spin in the second half of its cycle', function()
        local expected =
        {
            { 0, 'spot' }, { 299, 'spot' }, { 300, 'spin' }, { 599, 'spin' },
        }
        for _, name in ipairs({ 'Limsa_Shipport', 'Thanalan_Ferry_Shipport' }) do
            for _, row in ipairs(expected) do
                for _, cycle in ipairs({ 0, 5000003 }) do
                    local entity, player, npc, played, calls = loadDockPort(name, cycle * 600 + row[1])
                    entity.onSpawn(player, npc)
                    assert(#played == 1 and played[1] == row[2],
                        name .. ' second ' .. row[1] .. ' should play ' .. row[2])
                    entity.onEventStarted(player, npc, '')
                    assert(#played == 2 and played[2] == row[2] and calls.ended == 1)
                end
            end
        end
    end)

    it('starts the ferry dock ship clip at the seconds it has already run', function()
        local expected =
        {
            { 0,   'spot', 0 },
            { 120, 'spot', 120 },
            { 299, 'spot', 299 },
            { 300, 'spin', 0 },
            { 450, 'spin', 150 },
            { 599, 'spin', 299 },
        }
        for _, name in ipairs({ 'Limsa_Shipport', 'Thanalan_Ferry_Shipport' }) do
            for _, row in ipairs(expected) do
                local entity, player, npc = loadDockPort(name, 5000003 * 600 + row[1])
                local started = {}
                npc.playBgAnimation = function(_self, animation, offset, plainFirst)
                    started[#started + 1] = { animation, offset, plainFirst }
                end
                entity.onSpawn(player, npc)
                assert(#started == 1 and started[1][1] == row[2] and started[1][2] == row[3],
                    name .. ' second ' .. row[1] .. ' should start ' .. row[2] .. ' at ' .. row[3])
                assert(started[1][3] == nil, name .. ' sends the scheduler call alone, even at offset zero')
            end
        end
    end)

    local function loadRouteLand(actorName, serverTime)
        local env = airshipEnv()
        loadScript('scripts/data/airship.lua', env)
        loadScript('scripts/globals/airship.lua', env)
        loadScript('scripts/data/ferry.lua', env)
        loadScript('scripts/globals/ferry.lua', env)
        local entity = loadScript('scripts/actor_templates/mapobj/MapObjShipRouteLand.lua', env)
        local played = {}
        local npc =
        {
            actorName = actorName,
            playBgAnimation = function(_self, name)
                played[#played + 1] = name
            end,
        }
        local player, calls = makePlayer()
        player.getServerTime = function() return serverTime end
        return entity, player, npc, played, calls
    end

    it('plays the ferry route-land animations and initializes the idle arrival coast', function()
        local expected =
        {
            Ferry_Route_Nosceatothan =
            {
                { 0, 'fdot' }, { 239, 'fdot' }, { 240, nil }, { 359, nil }, { 360, nil }, { 599, nil },
            },
            Ferry_Route_Thantonoscea =
            {
                { 0, 'set0' }, { 239, 'set0' }, { 240, 'set0' }, { 359, 'set0' }, { 360, 'fdin' }, { 599, 'fdin' },
            },
        }
        for name, rows in pairs(expected) do
            for _, row in ipairs(rows) do
                for _, cycle in ipairs({ 0, 5000003 }) do
                    local entity, player, npc, played, calls = loadRouteLand(name, cycle * 600 + row[1])
                    entity.onSpawn(player, npc)
                    assert(#played == (row[2] and 1 or 0) and played[1] == row[2],
                        name .. ' second ' .. row[1] .. ' should play ' .. tostring(row[2]))
                    entity.onEventStarted(player, npc, '')
                    assert(#played == (row[2] and 2 or 0) and calls.ended == 1)
                end
            end
        end
    end)

    it('starts the deck route-land clips at the offsets the client scheduler uses', function()
        local expected =
        {
            Ferry_Route_Nosceatothan = { { 0, 'fdot', 240 }, { 100, 'fdot', 140 }, { 239, 'fdot', 1 } },
            Ferry_Route_Thantonoscea = { { 360, 'fdin', 0 }, { 500, 'fdin', 140 }, { 599, 'fdin', 239 } },
        }
        for name, rows in pairs(expected) do
            for _, row in ipairs(rows) do
                local entity, player, npc = loadRouteLand(name, 5000003 * 600 + row[1])
                local started = {}
                npc.playBgAnimation = function(_self, animation, offset, plainFirst)
                    started[#started + 1] = { animation, offset, plainFirst }
                end
                entity.onSpawn(player, npc)
                assert(#started == 1 and started[1][1] == row[2] and started[1][2] == row[3],
                    name .. ' second ' .. row[1] .. ' should start ' .. row[2] .. ' at ' .. row[3])
                assert(started[1][3] == true, name .. ' sends the plain animation before the scheduler call')
            end
        end
    end)

    it('leaves other deck actors without a route-land animation', function()
        local entity, player, npc, played = loadRouteLand('Ferry_Door1_Thantonoscea', 0)
        entity.onSpawn(player, npc)
        assert(#played == 0)
    end)

    it('keeps quest routing at its two attendant NPCs', function()
        local entries = {}
        local exits = {}
        local questStarts = {}
        local questFinishes = {}
        local env = airshipEnv()
        env.bahamut.airship =
        {
            handleEntry = function(_player, npc)
                entries[#entries + 1] = npc:getActorClassId()
            end,
            handleExit = function(_player, zoneId)
                exits[#exits + 1] = zoneId
            end,
        }
        env.bahamut.questDispatch =
        {
            tryRouteEvent = function(_player, _npc, actorName)
                questStarts[#questStarts + 1] = actorName
                return actorName == 'Lionnellais'
            end,
            tryRouteEventFinish = function(_player, _npc, actorName, eventName)
                questFinishes[#questFinishes + 1] = { actorName, eventName }
            end,
        }
        local lionnellais = loadScript('scripts/zones/Gridania/npcs/Lionnellais.lua', env)
        local stangyth = loadScript('scripts/zones/Uldah/npcs/Stangyth.lua', env)
        local faezbroes = loadScript('scripts/zones/Limsa_Lominsa/npcs/Faezbroes.lua', env)
        local wineburg = loadScript('scripts/zones/Limsa_Lominsa/npcs/Wineburg.lua', env)
        local hida = loadScript('scripts/zones/Gridania/npcs/Hida.lua', env)
        local lunnie = loadScript('scripts/zones/Uldah/npcs/Lunnie.lua', env)

        local player = { endEvent = function() end, getEventName = function() return '' end }
        lionnellais.onEventStarted(player, makeNpc(attendantActorClass.LIONNELLAIS))
        stangyth.onEventStarted(player, makeNpc(attendantActorClass.STANGYTH))
        faezbroes.onEventStarted(player, makeNpc(attendantActorClass.FAEZBROES))
        wineburg.onEventStarted(player, makeNpc(attendantActorClass.WINEBURG))
        hida.onEventStarted(player, makeNpc(attendantActorClass.HIDA))
        lunnie.onEventStarted(player, makeNpc(attendantActorClass.LUNNIE))
        lionnellais.onEventUpdate(player, makeNpc(attendantActorClass.LIONNELLAIS))
        stangyth.onEventUpdate(player, makeNpc(attendantActorClass.STANGYTH))

        assert(#questStarts == 2 and questStarts[1] == 'Lionnellais' and questStarts[2] == 'Stangyth',
            'only the two quest attendants should ask quest dispatch first')
        assert(#entries == 2 and entries[1] == attendantActorClass.STANGYTH and entries[2] == attendantActorClass.FAEZBROES,
            'Lionnellais quest handling should take priority over boarding')
        assert(#exits == 3 and exits[1] == enums.zone.LIMSA_LOMINSA and
            exits[2] == enums.zone.GRIDANIA and exits[3] == enums.zone.ULDAH_209,
            'landing attendants should pass their city zone to the shared exit handler')
        assert(#questFinishes == 2 and questFinishes[1][1] == 'Lionnellais' and questFinishes[2][1] == 'Stangyth',
            'only the two quest attendants should finish quest events')
        assert(faezbroes.onEventUpdate == nil and wineburg.onEventUpdate == nil and
            hida.onEventUpdate == nil and lunnie.onEventUpdate == nil,
            'attendants without quest routes should not install finish hooks')
    end)
end)
