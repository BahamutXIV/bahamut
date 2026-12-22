-----------------------------------
-- Spec: All Saints' Wake
-----------------------------------
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/music.lua')
local event = require('events/all_saints_wake')
-- One Eorzean hour in real milliseconds.
local EORZEA_HOUR_MS = 175000

local function withMode(mode, body)
    return function()
        -- Preserve Lua errors across the scoped native mode wrapper.
        local failed, failure = false, nil
        bahamut.test.withAllSaintsWakeMode(mode, function()
            local ok, err = pcall(body)
            if not ok then
                failed, failure = true, err
            end
        end)
        if failed then
            error(failure, 0)
        end
    end
end

describe('quest', function()
    local questId = bahamut.quest.seasonal.allSaintsWake.IMPISH_IMPOSITIONS

    local function packet(result, name)
        for i = 1, #result.clientSends do
            local current = result.clientSends[i]
            if current.opcode == 0x0130 then
                local chars = {}
                for offset = 0x2A, 0x49 do
                    if current.payload[offset] == 0 then
                        break
                    end

                    chars[#chars + 1] = string.char(current.payload[offset])
                end

                if table.concat(chars) == name then
                    return current
                end
            end
        end
    end

    local function params(current)
        local values = {}
        local offset = 0x4A
        while current.payload[offset] ~= 0x0F do
            local kind = current.payload[offset]
            local width = kind == 0x0C and 1 or kind == 0x1B and 2 or 4
            assert(kind == 0 or kind == 1 or kind == 6 or kind == 0x0C or kind == 0x1B)
            local value = 0
            for i = 1, width do
                value = value * 256 + current.payload[offset + i]
            end

            values[#values + 1] = { kind = kind, value = value }
            offset = offset + width + 1
        end

        return values
    end

    local function ended(result)
        assert(result.succeeded, result.errorName)
        for i = 1, #result.clientSends do
            if result.clientSends[i].opcode == 0x0131 then
                return
            end
        end

        error('expected event end after resuming the seasonal interaction')
    end

    local function answer(player, actorId, result)
        local unsigned = result < 0 and result + 4294967296 or result
        return player:updateEvent(actorId, nil,
            {
                0,
                math.floor(unsigned / 16777216) % 256,
                math.floor(unsigned / 65536) % 256,
                math.floor(unsigned / 256) % 256,
                unsigned % 256,
                0x0F,
            })
    end

    local function seasonalActor(packets, slot)
        for i = 1, #packets do
            local current = packets[i]
            local number = current.sourceId % 0x80000
            if current.opcode == 0x00CA and number >= 0x30000 and number < 0x31000 and
                number % 0x100 == slot then
                return current.sourceId
            end
        end
    end

    local function resident(app, city, id, completed, position)
        position = position or city.runnerHome
        local player = app:newPlayer(
            {
                sessionId = id,
                zoneId = completed == nil and city.runnerZoneId or city.impZoneId,
                name = 'QuestLua' .. tostring(id),
                gmLevel = 3,
                x = position[1],
                y = position[2],
                z = position[3],
                rotation = position[4],
                quests = completed == false and { { id = questId, phase = 0 } } or {},
                completed = completed == true and { questId } or {},
            })
        local login = player:login()
        assert(login.succeeded, login.errorName)
        assert(player:completeZoneIn().succeeded)
        return player, login
    end

    it('retains the localized bank for the single native producer', function()
        assert(#event.riddles == 20 and event.newRiddle == nil)
        for index, group in ipairs(event.riddles) do
            assert(#group == 6)
            local seen = {}
            for candidate = 2, 6 do
                assert(group[candidate] > group[1] and group[candidate] <= group[1] + 5)
                assert(not seen[group[candidate]])
                seen[group[candidate]] = true
            end

            if index == 18 then
                assert(group[2] == group[1] + 5 and group[3] == group[1] + 1 and group[4] == group[1] + 4)
            else
                assert(group[2] == group[1] + 1)
            end
        end
    end)

    it('uses city offers, selected acceptance and completed runner topics', withMode('on', function()
        local app = bahamut.test.newApplication()
        app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS, 10, 18)
        app:tickWorld(19 * EORZEA_HOUR_MS)
        local starts = { 'processEventHWLStart', 'processEventHWGStart', 'processEventHWUStart' }
        for index, city in ipairs(event.cities) do
            local player, login = resident(app, city, 0xC100 + index)
            local runner = seasonalActor(login.zoneInClientSends, 0)
            assert(runner)
            local first = player:startEvent(runner, 'talkDefault', 1)
            assert(first.succeeded, first.errorName)
            local delegate = packet(first, 'delegateEvent')
            assert(delegate)
            assert(delegate.payload[0x4A] == 6 and delegate.payload[0x4F] == 6)
            local bytes = {}
            for offset = 0x55, #delegate.payload do
                if delegate.payload[offset] == 0 then break end

                bytes[#bytes + 1] = string.char(delegate.payload[offset])
            end

            assert(table.concat(bytes) == starts[index])
            assert(answer(player, runner, 0).succeeded)
            assert(not player:hasQuest(questId))
            for _, declined in ipairs({ -3, 2 }) do
                assert(player:startEvent(runner, 'talkDefault', 1).succeeded)
                assert(answer(player, runner, declined).succeeded)
                assert(not player:hasQuest(questId))
            end

            assert(player:startEvent(runner, 'talkDefault', 1).succeeded)
            assert(answer(player, runner, 1).succeeded)
            assert(player:hasQuest(questId) and player:questPhase(questId) == 0)
            assert(player:getCharVar('Quest[110800]Milestone:hunt:start') == 1)
            local holding = player:startEvent(runner, 'talkDefault', 1)
            assert(packet(holding, 'delegateEvent') and player:hasQuest(questId))
            ended(answer(player, runner, 3))
            assert(player:sendChat('!quest remove 110800').succeeded)
            assert(not player:hasQuest(questId))
            assert(player:sendChat('!quest add 110800').succeeded)
            assert(player:sendChat('!quest complete 110800').succeeded)
            local completed = player:startEvent(runner, 'talkDefault', 1)
            assert(completed.succeeded, completed.errorName)
            assert(not packet(completed, 'delegateEvent') and not player:hasQuest(questId))
        end
    end))

    it('joins every city actor, topic, marker, home and prize record', function()
        if not (bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
            dofile('scripts/tests/helpers/msq_sandbox.lua')
        end

        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/journal_marker.lua')
        dofile('scripts/enum/zone.lua')
        local quest = bahamut.test.msq.loadFixtureScript(
            'scripts/quests/seasonal/all_saints_wake/Impish_Impositions.lua')
        assert(quest.questId == questId)
        local function same(actual, expected)
            assert(type(actual) == type(expected))
            if type(expected) ~= 'table' then
                assert(actual == expected)
                return
            end

            local actualCount, expectedCount = 0, 0
            for _ in pairs(actual) do actualCount = actualCount + 1 end

            for key, value in pairs(expected) do
                expectedCount = expectedCount + 1
                same(actual[key], value)
            end

            assert(actualCount == expectedCount)
        end

        local expectedCities =
        {
            {
                zones = { 133, 230 },
                layouts = { 121, 131 },
                runnerClassId = 1001789,
                runnerName = 'Ursielle',
                runnerZoneId = 230,
                impZoneId = 230,
                disguiseClasses = { 1001792, 1001793, 1001794 },
                impSlots = 3,
                runnerHome = { -437.483, 40.000, 289.494, -3.120 },
                homes =
                {
                    { imp = { -785.340, 12.000, 221.665, 0.000 }, basket = { -786.662, 12.000, 224.638, 0.000 } },
                    { imp = { -759.880, 11.654, 386.380, 2.371 }, basket = { -759.880, 11.788, 389.380, 2.371 } },
                    { imp = { -513.663, 42.300, 35.116, 0.000 },  basket = { -515.392, 42.300, 32.780, 0.000 } },
                    { imp = { -83.245, 30.000, 176.216, 0.000 },  basket = { -86.430, 29.889, 180.515, 0.000 } },
                    { imp = { -400.142, 39.000, 419.611, 0.000 }, basket = { -402.235, 39.000, 421.009, 0.000 } },
                    { imp = { -496.235, 40.202, 240.315, 0.000 }, basket = { -494.794, 40.000, 237.228, 0.000 } },
                    { imp = { -274.172, 12.000, 192.991, 0.000 }, basket = { -270.078, 12.000, 193.316, 0.000 } },
                    { imp = { -618.947, 28.797, -84.349, 0.000 }, basket = { -616.269, 29.283, -83.973, 0.000 } },
                    { imp = { -640.001, 15.500, 236.690, 0.000 }, basket = { -643.795, 15.500, 237.826, 0.000 } },
                    { imp = { -623.235, 4.000, 369.502, 0.000 },  basket = { -623.139, 4.000, 366.044, 0.000 } },
                    { imp = { -495.793, 39.900, 356.793, 0.000 }, basket = { -498.515, 39.900, 358.028, 0.000 } },
                    { imp = { -178.100, 15.003, 194.223, 0.000 }, basket = { -182.095, 15.003, 194.408, 0.000 } },
                    { imp = { -411.411, 42.500, 332.415, 0.000 }, basket = { -409.394, 42.500, 335.829, 0.000 } },
                    { imp = { -488.395, 42.500, 437.064, 0.000 }, basket = { -488.790, 42.500, 432.875, 0.000 } },
                    { imp = { -572.520, 42.000, -23.281, 0.000 }, basket = { -570.270, 42.000, -21.060, 0.000 } },
                    { imp = { -859.747, 4.000, 270.962, 0.000 },  basket = { -858.107, 4.000, 267.223, 0.000 } },
                    { imp = { -495.531, 40.000, 300.638, 0.000 }, basket = { -495.031, 40.000, 304.546, 0.000 } },
                    { imp = { -542.076, 18.000, 174.220, 0.000 }, basket = { -538.413, 18.000, 172.635, 0.000 } },
                    { imp = { -712.439, 16.000, 239.349, 0.000 }, basket = { -708.440, 16.000, 239.430, 0.000 } },
                    { imp = { -424.250, 42.002, 377.592, 0.000 }, basket = { -421.989, 42.215, 374.525, 0.000 } },
                    { imp = { -472.483, 44.472, 395.233, 0.000 }, basket = { -473.487, 44.500, 398.857, 0.000 } },
                    { imp = { -542.283, 42.000, 4.561, 0.000 },   basket = { -546.125, 42.000, 3.781, 0.000 } },
                },
            },
            {
                zones = { 155, 206 },
                layouts = { 321, 331 },
                runnerClassId = 1001790,
                runnerName = 'Mudede',
                runnerZoneId = 206,
                impZoneId = 206,
                disguiseClasses = { 1001795, 1001796, 1001797 },
                impSlots = 3,
                runnerHome = { 40.065, 10.328, -1292.779, -1.967 },
                homes =
                {
                    { imp = { -81.320, 17.200, -1475.830, 0.000 },  basket = { -78.320, 17.200, -1475.830, 0.000 } },
                    { imp = { -78.320, 17.312, -1481.830, 0.000 },  basket = { -78.320, 17.355, -1484.830, 0.000 } },
                    { imp = { 151.730, 25.964, -1570.390, 0.000 },  basket = { 154.730, 25.812, -1570.390, 0.000 } },
                    { imp = { -347.502, 6.243, -1691.836, 0.000 },  basket = { -344.632, 6.821, -1688.650, 0.000 } },
                    { imp = { 228.211, 11.747, -1252.685, 0.000 },  basket = { 228.280, 12.000, -1255.684, 0.000 } },
                    { imp = { -33.752, 7.875, -1248.716, 0.000 },   basket = { -37.035, 7.933, -1250.131, 0.000 } },
                    { imp = { -96.060, 10.469, -1640.475, 0.000 },  basket = { -96.107, 9.962, -1636.697, 0.000 } },
                    { imp = { -201.639, 24.324, -1408.177, 0.000 }, basket = { -197.325, 23.854, -1408.165, 0.000 } },
                    { imp = { 43.225, 17.158, -1360.151, 0.000 },   basket = { 45.096, 16.713, -1357.740, 0.000 } },
                    { imp = { 97.566, 12.702, -1228.486, 0.000 },   basket = { 96.194, 12.812, -1230.875, 0.000 } },
                    { imp = { -97.788, 17.634, -1348.750, 0.000 },  basket = { -101.050, 17.975, -1349.803, 0.000 } },
                    { imp = { 36.836, 9.905, -1269.958, 0.000 },    basket = { 39.929, 10.297, -1269.971, 0.000 } },
                    { imp = { -309.550, 8.446, -1654.033, 0.000 },  basket = { -305.620, 8.789, -1652.778, 0.000 } },
                    { imp = { 31.935, 12.042, -1315.015, 0.000 },   basket = { 29.582, 11.989, -1311.206, 0.000 } },
                    { imp = { -25.897, 9.138, -1286.523, 0.000 },   basket = { -27.086, 8.979, -1282.027, 0.000 } },
                    { imp = { 1.284, 8.750, -1261.331, 0.000 },     basket = { 2.944, 8.852, -1257.599, 0.000 } },
                    { imp = { 81.920, 10.466, -1259.902, 0.000 },   basket = { 82.732, 10.446, -1255.588, 0.000 } },
                    { imp = { -122.583, 16.035, -1332.183, 0.000 }, basket = { -118.834, 16.057, -1333.569, 0.000 } },
                    { imp = { 13.379, 8.043, -1293.394, 0.000 },    basket = { 12.336, 7.898, -1296.622, 0.000 } },
                    { imp = { 55.821, 11.277, -1252.891, 0.000 },   basket = { 59.723, 10.643, -1252.553, 0.000 } },
                    { imp = { -330.632, 8.000, -1673.893, 0.000 },  basket = { -333.608, 8.000, -1676.857, 0.000 } },
                    { imp = { -118.993, 17.869, -1359.801, 0.000 }, basket = { -115.092, 17.869, -1356.634, 0.000 } },
                },
            },
            {
                zones = { 175, 209 },
                layouts = { 421, 431 },
                runnerClassId = 1001791,
                runnerName = 'Yvane',
                runnerZoneId = 175,
                impZoneId = 209,
                disguiseClasses = { 1001798, 1001799, 1001800 },
                impSlots = 3,
                runnerHome = { -169.553, 192.000, 27.672, 0.000 },
                homes =
                {
                    { imp = { 44.210, 195.741, 255.860, 0.000 },   basket = { 44.210, 195.701, 258.860, 0.000 } },
                    { imp = { -96.630, 195.578, 321.100, 0.000 },  basket = { -93.630, 195.936, 321.100, 0.000 } },
                    { imp = { -284.070, 206.350, 224.300, 0.000 }, basket = { -284.070, 206.350, 227.300, 0.000 } },
                    { imp = { -136.674, 272.000, 150.796, 0.000 }, basket = { -138.127, 272.000, 154.552, 0.000 } },
                    { imp = { -237.966, 200.001, 129.770, 0.000 }, basket = { -236.517, 200.000, 125.828, 0.000 } },
                    { imp = { -190.741, 194.500, 187.650, 0.000 }, basket = { -193.295, 194.600, 186.683, 0.000 } },
                    { imp = { -223.110, 198.000, 164.748, 0.000 }, basket = { -226.228, 198.206, 161.968, 0.000 } },
                    { imp = { -131.742, 271.200, 178.056, 0.000 }, basket = { -129.728, 271.200, 176.284, 0.000 } },
                    { imp = { -226.033, 196.000, 107.492, 0.000 }, basket = { -228.263, 196.000, 110.740, 0.000 } },
                    { imp = { -240.811, 200.000, 153.708, 0.000 }, basket = { -239.806, 200.000, 157.514, 0.000 } },
                    { imp = { -199.714, 195.009, 169.222, 0.000 }, basket = { -196.069, 195.022, 168.856, 0.000 } },
                    { imp = { -180.565, 195.001, 175.527, 0.000 }, basket = { -184.195, 195.016, 175.018, 0.000 } },
                    { imp = { -125.900, 201.695, 258.680, 0.000 }, basket = { -125.900, 201.595, 262.680, 0.000 } },
                    { imp = { -120.080, 200.350, 278.560, 0.000 }, basket = { -120.080, 200.350, 282.560, 0.000 } },
                    { imp = { -136.170, 201.765, 272.450, 0.000 }, basket = { -132.170, 201.948, 272.450, 0.000 } },
                    { imp = { 61.190, 194.350, 255.570, 0.000 },   basket = { 65.190, 194.350, 255.570, 0.000 } },
                    { imp = { -108.040, 194.350, 317.080, 0.000 }, basket = { -108.040, 194.350, 321.080, 0.000 } },
                    { imp = { 50.720, 195.890, 262.320, 0.000 },   basket = { 50.720, 195.568, 266.320, 0.000 } },
                    { imp = { 48.750, 194.748, 249.010, 0.000 },   basket = { 52.750, 194.403, 249.010, 0.000 } },
                    { imp = { -130.310, 201.806, 278.120, 0.000 }, basket = { -130.310, 202.350, 282.120, 0.000 } },
                    { imp = { -131.170, 201.550, 266.450, 0.000 }, basket = { -131.170, 201.946, 270.450, 0.000 } },
                    { imp = { -100.340, 195.550, 314.780, 0.000 }, basket = { -96.340, 195.636, 314.780, 0.000 } },
                },
            },
        }
        same(event.cities, expectedCities)
        assert(event.questId == 110800 and event.basketClassId == 1200254 and event.cookieItemId == 3010417)
        same(event.prizes,
            {
                { itemId = 8013301, cookieCost = 3,  menuReturn = 11 },
                { itemId = 8013302, cookieCost = 10, menuReturn = 12 },
                { itemId = 8013303, cookieCost = 50, menuReturn = 13 },
                { itemId = 8013304, cookieCost = 99, menuReturn = 14 },
            })
        local basketTopics = bahamut.questDispatch._topics[1200254]
        assert(#basketTopics == 1 and basketTopics[1].staticActor == 'Spl0i2')
        assert(type(basketTopics[1].onTrigger) == 'function')
        local impNames =
        {
            { 'Halloween_Imp_0_1', 'Halloween_Imp_0_2', 'Halloween_Imp_0_3' },
            { 'Halloween_Imp_1_1', 'Halloween_Imp_1_2', 'Halloween_Imp_1_3' },
            { 'Halloween_Imp_2_1', 'Halloween_Imp_2_2', 'Halloween_Imp_2_3' },
        }
        for index, city in ipairs(expectedCities) do
            local runner = quest.sections[1][city.runnerZoneId][city.runnerName]
            assert(type(quest.offers[1][city.runnerZoneId][city.runnerName].onTrigger) == 'function')
            local runnerTopics = bahamut.questDispatch._topics[city.runnerClassId]
            assert(#runnerTopics == 1 and runnerTopics[1].staticActor == 'Spl0i2')
            assert(runnerTopics[1].onTrigger == runner.onTrigger)
            for slot, name in ipairs(impNames[index]) do
                local topics = bahamut.questDispatch._topics[city.disguiseClasses[slot]]
                assert(#topics == 1 and topics[1].staticActor == 'Spl0i2')
                assert(topics[1].onTrigger == quest.sections[1][city.impZoneId][name].onTrigger)
            end
        end

        local zone = 230
        local enabled = true
        local player =
        {
            getZoneId = function() return zone end,
            getAllSaintsWakeState = function() return { active = enabled } end,
            getCharVar = function() return 0 end,
        }
        local owned = { getPhase = function() return 0 end }
        local expected =
        {
            { 11500701, 11500704, 11500705, 11500706 },
            { 11500702, 11500707, 11500708 },
            { 11500703, 11500709, 11500710, 11500711 },
        }
        for index, city in ipairs(expectedCities) do
            for _, cityZone in ipairs(city.zones) do
                zone = cityZone
                same({ quest.getJournalMarkers(player, owned) }, expected[index])
                local classes = {}
                for _, entry in ipairs(quest.phases[0].enpcs) do
                    if entry.when(player) then classes[#classes + 1] = entry.enpc end
                end

                same(classes, { city.runnerClassId, unpack(city.disguiseClasses) })
            end
        end

        zone = 131
        assert(#{ quest.getJournalMarkers(player, owned) } == 0)
        zone = 230
        enabled = false
        assert(#{ quest.getJournalMarkers(player, owned) } == 0)
        quest.onStateChange(player,
            {
                setENpc = function() error('inactive quest must not publish ENpc changes') end,
            })
    end)

    it('ends an offer resumed after an off and on replacement', withMode('auto', function()
        local app = bahamut.test.newApplication()
        app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS, 10, 18)
        app:tickWorld(19 * EORZEA_HOUR_MS)
        local city = event.cities[1]
        local player, login = resident(app, city, 0xC400)
        local runner = seasonalActor(login.zoneInClientSends, 0)
        assert(runner and player:startEvent(runner, 'talkDefault', 1).succeeded)
        app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS, 11, 16)
        app:tickWorld(19 * EORZEA_HOUR_MS)
        app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS, 10, 18)
        app:tickWorld(19 * EORZEA_HOUR_MS)
        ended(answer(player, runner, 1))
        assert(not player:hasQuest(questId))
    end))

    it('resumes a pending runner offer at dusk and refuses its stale authority', withMode('auto', function()
        local app = bahamut.test.newApplication()
        app:setAllSaintsWakeClock(18 * EORZEA_HOUR_MS, 10, 18)
        app:tickWorld(18 * EORZEA_HOUR_MS)
        local player, login = resident(app, event.cities[1], 0xC401)
        local runner = seasonalActor(login.zoneInClientSends, 0)
        assert(runner)
        local offer = player:startEvent(runner, 'talkDefault', 1)
        assert(offer.succeeded and packet(offer, 'delegateEvent'), offer.errorName)
        local generation = app:luaGlobalNumber('bahamut.events.all_saints_wake.state.generation')
        -- The runner and parked coroutine survive dusk; only seasonal authority changes.
        app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS, 10, 18)
        app:tickWorld(19 * EORZEA_HOUR_MS)
        assert(app:luaGlobalNumber('bahamut.events.all_saints_wake.state.generation') == generation + 1)
        ended(answer(player, runner, 1))
        assert(not player:hasQuest(questId))
        assert(player:getCharVar('Quest[110800]Milestone:hunt:start') == 0)
        -- A fresh offer on the same actor remains eligible and can accept.
        offer = player:startEvent(runner, 'talkDefault', 1)
        assert(offer.succeeded and packet(offer, 'delegateEvent'), offer.errorName)
        ended(answer(player, runner, 1))
        assert(player:hasQuest(questId))
    end))

    it('runs every riddle outcome and success controls in all cities', withMode('auto', function()
        local app = bahamut.test.newApplication()
        local first = true
        for cityIndex, city in ipairs(event.cities) do
            -- Shared callback and authority branches run in Limsa; each other city keeps success.
            local outcomes = cityIndex == 1 and { 0, 1, -3, 'replaced', 'dawn', 'lease', 'off', 'completed' } or { 0 }
            for caseIndex, outcome in ipairs(outcomes) do
                if not first then app:reset() end

                first = false
                app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS, 10, 18)
                app:tickWorld(19 * EORZEA_HOUR_MS)
                local player, actor
                for homeIndex, home in ipairs(city.homes) do
                    local candidate, login = resident(app, city,
                        0xD000 + cityIndex * 256 + caseIndex * 24 + homeIndex,
                        outcome == 'completed', home.imp)
                    actor = seasonalActor(login.zoneInClientSends, 1)
                    if actor then
                        player = candidate
                        break
                    end
                end

                assert(player and actor)
                local start = player:startEvent(actor, 'talkDefault', 1)
                assert(start.succeeded, start.errorName)
                if outcome == 'completed' then
                    assert(packet(start, 'switchEvent'))
                    start = player:updateEvent(actor, nil, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0x0F })
                end

                assert(packet(start, 'firstUboa'))
                local transform = params(packet(start, 'firstUboa'))
                assert(#transform == 1 and transform[1].kind == 6)
                if outcome == 'replaced' then
                    assert(player:sendChat('!quest remove 110800').succeeded)
                    assert(player:sendChat('!quest add 110800').succeeded)
                elseif outcome == 'dawn' then
                    app:setAllSaintsWakeClock(29 * EORZEA_HOUR_MS, 10, 18)
                    app:tickWorld(29 * EORZEA_HOUR_MS)
                elseif outcome == 'lease' then
                    app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS + 120000, 10, 18)
                elseif outcome == 'off' then
                    app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS, 11, 16)
                    app:tickWorld(19 * EORZEA_HOUR_MS)
                end

                local normal = answer(player, actor, 0)
                if type(outcome) == 'string' and outcome ~= 'completed' then
                    ended(normal)
                    assert(not packet(normal, 'firstTalkNomalEvent'))
                else
                    assert(normal.succeeded and packet(normal, 'firstTalkNomalEvent'), normal.errorName)
                    local question = params(packet(normal, 'firstTalkNomalEvent'))
                    local ask = answer(player, actor, 0)
                    assert(ask.succeeded and packet(ask, 'firstTalkAskEvent'), ask.errorName)
                    local choices = params(packet(ask, 'firstTalkAskEvent'))
                    assert(#choices == 6 and choices[1].kind == 6 and choices[2].value == question[1].value)
                    local expected = choices[6].value
                    assert(expected >= 1 and expected <= 3)
                    assert(choices[expected + 2].value == question[1].value + 1)
                    ended(answer(player, actor, outcome == 'completed' and 1 or outcome))
                    assert(player:hasQuest(questId) == (outcome ~= 'completed'))
                end
            end
        end
    end))

    it('shuffles question 18 with two alternatives through a real imp claim', withMode('on', function()
        local app = bahamut.test.newApplication()
        local city = event.cities[1]
        local q = bahamut.questText.impishImpositions.QUESTION_18
        -- Draws: riddle group, two alternatives, then the shuffle swaps for each answer position.
        local cases =
        {
            { draws = { 17, 0, 0, 2, 1 }, choices = { q + 1, q + 5, q + 4 } },
            { draws = { 17, 0, 0, 2, 0 }, choices = { q + 5, q + 1, q + 4 } },
            { draws = { 17, 2, 2, 0, 1 }, choices = { q + 3, q + 2, q + 1 } },
        }
        for caseIndex, case in ipairs(cases) do
            if caseIndex > 1 then app:reset() end

            app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS, 10, 18)
            app:tickWorld(19 * EORZEA_HOUR_MS)
            local player, actor
            for homeIndex, home in ipairs(city.homes) do
                local candidate, login = resident(app, city, 0xE000 + caseIndex * 32 + homeIndex, false, home.imp)
                actor = seasonalActor(login.zoneInClientSends, 1)
                if actor then
                    player = candidate
                    break
                end
            end

            assert(player and actor)
            app:setAllSaintsWakeDraws(case.draws)
            local start = player:startEvent(actor, 'talkDefault', 1)
            app:setAllSaintsWakeDraws(nil)
            assert(start.succeeded and packet(start, 'firstUboa'), start.errorName)
            local normal = answer(player, actor, 0)
            assert(normal.succeeded and packet(normal, 'firstTalkNomalEvent'), normal.errorName)
            assert(params(packet(normal, 'firstTalkNomalEvent'))[1].value == q)
            local ask = answer(player, actor, 0)
            assert(ask.succeeded and packet(ask, 'firstTalkAskEvent'), ask.errorName)
            local choices = params(packet(ask, 'firstTalkAskEvent'))
            assert(#choices == 6 and choices[2].value == q)
            for index = 1, 3 do
                assert(choices[index + 2].value == case.choices[index],
                    'case ' .. caseIndex .. ' choice ' .. index .. ' was ' .. choices[index + 2].value)
            end

            assert(choices[6].value == caseIndex)
            ended(answer(player, actor, 0))
        end
    end))

    describe('settlement', function()
        -- Decode a little-endian float from a zero-based payload offset.
        local function floatAt(payload, offset)
            local b0, b1, b2, b3 = payload[offset + 1], payload[offset + 2], payload[offset + 3], payload[offset + 4]
            local sign = b3 >= 128 and -1 or 1
            local exponent = (b3 % 128) * 2 + math.floor(b2 / 128)
            local mantissa = (b2 % 128) * 65536 + b1 * 256 + b0
            if exponent == 0 then
                return sign * mantissa * 2 ^ (-126 - 23)
            end

            return sign * (1 + mantissa / 8388608) * 2 ^ (exponent - 127)
        end

        local function atHome(packets, actorId, position)
            for index = 1, #packets do
                local current = packets[index]
                if current.opcode == 0x00CE and current.sourceId == actorId then
                    return math.abs(floatAt(current.payload, 8) - position[1]) < 0.001 and
                        math.abs(floatAt(current.payload, 12) - position[2]) < 0.001 and
                        math.abs(floatAt(current.payload, 16) - position[3]) < 0.001
                end
            end

            return false
        end

        local function textPayload(current)
            local bytes = {}
            for index = 1, #current.payload do
                bytes[#bytes + 1] = string.char(current.payload[index])
            end

            return table.concat(bytes)
        end

        local function heldCount(player, item)
            return player:itemCount(bahamut.inventoryLocation.NORMAL, item)
        end

        -- The GM removal command takes one item per call.
        local function clearHeld(player, item)
            for _ = 1, heldCount(player, item) do
                local result = player:sendChat('!delitem ' .. item)
                assert(result.succeeded, result.errorName)
            end

            assert(heldCount(player, item) == 0)
        end

        it('settles riddle, shared basket and four native prizes with continued access', withMode('on', function()
            local app = bahamut.test.newApplication()
            for cityIndex, city in ipairs(event.cities) do
                if cityIndex > 1 then app:reset() end

                local now = 19 * EORZEA_HOUR_MS
                app:setAllSaintsWakeClock(now, 10, 18)
                app:tickWorld(now)
                local player, actor, home
                for index, candidateHome in ipairs(city.homes) do
                    local candidate, login = resident(app, city, 0x15000 + cityIndex * 32 + index, false, candidateHome.imp)
                    actor = seasonalActor(login.zoneInClientSends, 1)
                    -- A nearby home can show the imp while its basket remains outside the stream radius.
                    if actor and atHome(login.zoneInClientSends, actor, candidateHome.imp) then
                        player, home = candidate, candidateHome
                        break
                    end
                end

                assert(player and actor, 'expected an imp at its authored home in city ' .. cityIndex)
                assert(packet(player:startEvent(actor, 'talkDefault', 1), 'firstUboa'))
                assert(packet(answer(player, actor, 0), 'firstTalkNomalEvent'))
                assert(packet(answer(player, actor, 0), 'firstTalkAskEvent'))
                local finished = answer(player, actor, 0)
                ended(finished)
                app:tickWorld(now + 1)
                local pending = player:drainPendingSessionSends()
                local basket
                for _, result in ipairs({ finished, pending }) do
                    for index = 1, #result.clientSends do
                        local current = result.clientSends[index]
                        if current.opcode == 0x00CC and textPayload(current):find('PopulaceStandard', 1, true) and
                            current.sourceId % 0x80000 >= 0x30000 then
                            basket = current.sourceId
                        end
                    end
                end

                assert(basket, 'expected the settled basket beside its imp home in city ' .. cityIndex)
                assert(heldCount(player, event.cookieItemId) == 9)
                local other = resident(app, city, 0x16000 + cityIndex, true, home.basket)
                for _, claimant in ipairs({ player, other }) do
                    local held = heldCount(claimant, event.cookieItemId)
                    local first = claimant:startEvent(basket, 'talkDefault', 1)
                    assert(first.succeeded and packet(first, 'switchEvent'), first.errorName)
                    ended(claimant:updateEvent(basket, nil, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0x0F }))
                    assert(heldCount(claimant, event.cookieItemId) == held + 3)
                    first = claimant:startEvent(basket, 'talkDefault', 1)
                    assert(first.succeeded)
                    ended(claimant:updateEvent(basket, nil, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0x0F }))
                    assert(heldCount(claimant, event.cookieItemId) == held + 3)
                end

                clearHeld(player, event.cookieItemId)
                assert(player:gotoZone(city.runnerZoneId, city.runnerHome[1], city.runnerHome[2], city.runnerHome[3]))
                assert(player:completeZoneIn().succeeded)
                local runner = 0x40000000 + city.runnerZoneId * 0x80000 + 0x30000 + (cityIndex - 1) * 0x100
                for _, quantity in ipairs({ 99, 99, 2 }) do
                    assert(player:sendChat('!additem ' .. event.cookieItemId .. ' ' .. quantity .. ' 1').succeeded)
                end

                for _, choice in ipairs({ 3, -3, 8 }) do
                    local menu = player:startEvent(runner, 'talkDefault', 1)
                    assert(menu.succeeded and packet(menu, 'delegateEvent'), menu.errorName)
                    ended(answer(player, runner, choice))
                    assert(player:hasQuest(questId))
                end

                for prizeIndex, prize in ipairs(event.prizes) do
                    local menu = player:startEvent(runner, 'talkDefault', 1)
                    assert(menu.succeeded, menu.errorName)
                    if prizeIndex > 1 then
                        assert(packet(menu, 'switchEvent'))
                        menu = player:updateEvent(runner, nil, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0x0F })
                    end

                    assert(packet(menu, 'delegateEvent'))
                    ended(answer(player, runner, prize.menuReturn))
                    assert(not player:hasQuest(questId))
                    -- Keep the prize held until the duplicate ownership refusal has run.
                    menu = player:startEvent(runner, 'talkDefault', 1)
                    assert(menu.succeeded and packet(menu, 'switchEvent'), menu.errorName)
                    menu = player:updateEvent(runner, nil, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0x0F })
                    assert(packet(menu, 'delegateEvent'))
                    ended(answer(player, runner, prize.menuReturn))
                    assert(heldCount(player, prize.itemId) == 1)
                end

                assert(heldCount(player, event.cookieItemId) == 38)
                app:setAllSaintsWakeClock(now + math.ceil(20 * EORZEA_HOUR_MS / 60), 10, 18)
                app:tickWorld(now + math.ceil(20 * EORZEA_HOUR_MS / 60))
                local expired = other:startEvent(basket, 'talkDefault', 1)
                assert(not packet(expired, 'delegateEvent'))
                assert(heldCount(other, event.cookieItemId) == 3)
            end
        end))

        it('ends an imp wait before dawn or off removes its actor', withMode('auto', function()
            local app = bahamut.test.newApplication()
            for boundaryIndex, boundary in ipairs({ 'dawn', 'off' }) do
                if boundaryIndex > 1 then app:reset() end

                local now = 19 * EORZEA_HOUR_MS
                app:setAllSaintsWakeClock(now, 10, 18)
                app:tickWorld(now)
                local city = event.cities[1]
                local player, actor
                for index, home in ipairs(city.homes) do
                    local candidate, login = resident(app, city, 0x17000 + index, false, home.imp)
                    actor = seasonalActor(login.zoneInClientSends, 1)
                    if actor then
                        player = candidate
                        break
                    end
                end

                assert(player and packet(player:startEvent(actor, 'talkDefault', 1), 'firstUboa'))
                local later = boundary == 'dawn' and 29 * EORZEA_HOUR_MS or now
                app:setAllSaintsWakeClock(later, boundary == 'off' and 11 or 10, boundary == 'off' and 16 or 18)
                app:tickWorld(later)
                local waiting = player:drainPendingSessionSends()
                for index = 1, #waiting.clientSends do
                    local current = waiting.clientSends[index]
                    assert(current.opcode ~= 0x00CB or current.sourceId ~= actor)
                end

                local resumed = answer(player, actor, 0)
                ended(resumed)
                assert(not packet(resumed, 'firstTalkNomalEvent'))
                app:tickWorld(later + 1)
                local removed = player:drainPendingSessionSends()
                local found = false
                for index = 1, #removed.clientSends do
                    local current = removed.clientSends[index]
                    if current.opcode == 0x00CB and current.sourceId == actor then found = true end
                end

                assert(found and heldCount(player, event.cookieItemId) == 0)
            end
        end))
    end)
end)

describe('population', function()
    local function seasonalActors(packets, className)
        local actors = {}
        for i = 1, #packets do
            local packet = packets[i]
            local number = packet.sourceId % 0x80000
            if packet.opcode == 0x00CC and number >= 0x30000 and number < 0x31000 then
                local name = ''
                for offset = 0x25, 0x44 do
                    local byte = packet.payload[offset]
                    if byte == 0 then
                        break
                    end

                    name = name .. string.char(byte)
                end

                if name == className then
                    actors[#actors + 1] = packet.sourceId
                end
            end
        end

        return actors
    end

    local function endsEvent(packets)
        for i = 1, #packets do
            if packets[i].opcode == 0x0131 then
                return true
            end
        end

        return false
    end

    it('initializes the specialized client class without nil values', function()
        local template = require('actor_templates.populace.PopulaceHalloweenTrans')
        local first, second, third, fourth = template.init()
        assert(first == false and second == false and third == 0 and fourth == 0)
    end)

    it('streams and dispatches three city populations without duplicate registrations', withMode('auto', function()
        local app = bahamut.test.newApplication()
        local hour = EORZEA_HOUR_MS
        app:setAllSaintsWakeClock(18 * hour, 10, 17)
        app:tickWorld(18 * hour)
        local baseline = app:actorSpawnCount()
        app:setAllSaintsWakeClock(18 * hour, 10, 18)
        app:tickWorld(18 * hour)
        assert(app:actorSpawnCount() == baseline + 3)
        local residents = {}
        for index, city in ipairs(event.cities) do
            assert(#city.homes == 22 and city.impSlots == 3)
            local home = city.runnerHome
            local player = app:newPlayer(
                {
                    sessionId = 0xB100 + index,
                    zoneId = city.runnerZoneId,
                    name = 'PopRunner' .. tostring(index),
                    x = home[1],
                    y = home[2],
                    z = home[3],
                    rotation = home[4],
                })
            local login = player:login()
            assert(login.succeeded, login.errorName)
            local actors = seasonalActors(login.zoneInClientSends, 'PopulaceStandard')
            assert(#actors == 1)
            assert(player:completeZoneIn().succeeded)
            local talk = player:startEvent(actors[1], 'talkDefault', 1)
            assert(talk.succeeded, talk.errorName)
            local refused = player:updateEvent(actors[1], nil, { 0, 0, 0, 0, 0, 0x0F })
            assert(refused.succeeded, refused.errorName)
            assert(endsEvent(refused.clientSends))
            residents[#residents + 1] = player
        end

        assert(event.cities[3].runnerZoneId == 175 and event.cities[3].impZoneId == 209)
        app:setAllSaintsWakeClock(19 * hour, 10, 18)
        app:tickWorld(19 * hour)
        assert(app:actorSpawnCount() == baseline + 12)
        for cityIndex, city in ipairs(event.cities) do
            local seen = {}
            local count = 0
            for homeIndex, home in ipairs(city.homes) do
                local player = app:newPlayer(
                    {
                        sessionId = 0xB200 + cityIndex * 32 + homeIndex,
                        zoneId = city.impZoneId,
                        name = 'PopImp' .. tostring(cityIndex) .. '_' .. tostring(homeIndex),
                        x = home.imp[1],
                        y = home.imp[2],
                        z = home.imp[3],
                        rotation = home.imp[4],
                    })
                local login = player:login()
                assert(login.succeeded, login.errorName)
                assert(player:completeZoneIn().succeeded)
                local actors = seasonalActors(login.zoneInClientSends, 'PopulaceHalloweenTrans')
                for _, actorId in ipairs(actors) do
                    if not seen[actorId] then
                        local talk = player:startEvent(actorId, 'talkDefault', 1)
                        assert(talk.succeeded, talk.errorName)
                        assert(endsEvent(talk.clientSends))
                        seen[actorId] = true
                        count = count + 1
                    end
                end

                player:drainPendingSessionSends()
                app:tickWorld(19 * hour + homeIndex)
                assert(#seasonalActors(player:drainPendingSessionSends().clientSends, 'PopulaceHalloweenTrans') == 0)
                assert(app:actorSpawnCount() == baseline + 12)
                residents[#residents + 1] = player
                if count == city.impSlots then
                    break
                end
            end

            assert(count == city.impSlots)
        end

        app:setAllSaintsWakeClock((24 + 5) * hour, 10, 18)
        app:tickWorld((24 + 5) * hour)
        assert(app:actorSpawnCount() == baseline + 3)
        app:setAllSaintsWakeClock((24 + 5) * hour, 11, 16)
        app:tickWorld((24 + 5) * hour)
        assert(app:actorSpawnCount() == baseline)
        for _, player in ipairs(residents) do
            player:drainPendingSessionSends()
        end

        app:tickWorld((24 + 5) * hour + 1)
        for _, player in ipairs(residents) do
            assert(#player:drainPendingSessionSends().clientSends == 0)
        end
    end))
end)

describe('lifecycle', function()
    it('keeps test applications inactive until explicitly enabled', function()
        local app = bahamut.test.newApplication()
        local baseline = app:actorSpawnCount()
        app:setAllSaintsWakeClock(19 * EORZEA_HOUR_MS, 10, 18)
        app:tickWorld(19 * EORZEA_HOUR_MS)
        assert(app:luaGlobalString('bahamut.events.all_saints_wake.state.phase') == 'off')
        assert(app:actorSpawnCount() == baseline)
    end)

    it('validates the auto, on and off setting', function()
        for _, mode in ipairs({ 'auto', 'on', 'off' }) do
            assert(pcall(event.evaluate, mode, 10, 18, 12))
        end

        for _, mode in ipairs({ 'ON', '', 'yes', true, 1 }) do
            local ok, message = pcall(event.evaluate, mode, 10, 18, 12)
            assert(not ok and string.find(message, 'ALL_SAINTS_WAKE', 1, true))
        end
    end)

    it('rejects an invalid native setting at production startup', function()
        bahamut.test.setSetting('main.ALL_SAINTS_WAKE', 'invalid')
        local ok, message = pcall(bahamut.test.newApplication)
        assert(not ok and message:find('main.ALL_SAINTS_WAKE must be auto, on, or off', 1, true), message)
    end)

    it('includes October 18 through November 15 and honors forced modes', function()
        for _, date in ipairs(
            {
                { 10, 17, false },
                { 10, 18, true },
                { 10, 31, true },
                { 11, 1,  true },
                { 11, 15, true },
                { 11, 16, false },
                { 1,  1,  false },
                { 12, 31, false },
            }) do
            local active = event.evaluate('auto', date[1], date[2], 12)
            assert(active == date[3])
            assert(event.evaluate('on', date[1], date[2], 12))
            assert(not event.evaluate('off', date[1], date[2], 12))
        end
    end)

    it('keeps encounters at 19:00 inclusive through 05:00 exclusive ET', function()
        for _, hour in ipairs({ 0, 4, 19, 23 }) do
            local active, night = event.evaluate('on', 1, 1, hour)
            assert(active and night)
        end

        for _, hour in ipairs({ 5, 12, 18 }) do
            local active, night = event.evaluate('on', 1, 1, hour)
            assert(active and not night)
        end

        local active, night = event.evaluate('off', 10, 31, 23)
        assert(not active and not night)
    end)

    it('uses validated state through production startup, arrival and ticks', withMode('auto', function()
        local app = bahamut.test.newApplication()
        local statePath = 'bahamut.events.all_saints_wake.state.'
        assert(app:luaGlobalNumber(statePath .. 'generation') == 1)
        local generation = 1
        local phase = app:luaGlobalString(statePath .. 'phase')
        assert(phase == 'off' or phase == 'day' or phase == 'night')
        local function checkState()
            local nextPhase = app:luaGlobalString(statePath .. 'phase')
            local nextGeneration = app:luaGlobalNumber(statePath .. 'generation')
            assert(nextGeneration == generation + (nextPhase == phase and 0 or 1))
            generation = nextGeneration
            phase = nextPhase
        end
        local player = app:newPlayer({ zoneId = 133 })
        local login = player:login()
        assert(login.succeeded, login.errorName)
        checkState()
        local first = player:advanceWorldTick(1)
        assert(first.succeeded, first.errorName)
        checkState()
        -- setSetting changes raw settings only. Native specs exercise validated reloads.
        for _, mode in ipairs({ 'on', 'off', 'invalid' }) do
            bahamut.test.setSetting('main.ALL_SAINTS_WAKE', mode)
            local tick = player:advanceWorldTick(1)
            assert(tick.succeeded, tick.errorName)
            checkState()
        end
    end))
end)

describe('decor', function()
    local function ids(packets, opcode)
        local result = {}
        for i = 1, #packets do
            local packet = packets[i]
            if packet.opcode == opcode then
                assert(#packet.payload >= 3)
                result[#result + 1] = packet.payload[1] + packet.payload[2] * 256
            end
        end

        return result
    end

    it('resets music through the client ChocoboRideCommand dismount', withMode('auto', function()
        local app = bahamut.test.newApplication()
        app:setAllSaintsWakeClock(0, 10, 17)
        app:tickWorld(0)
        local player = app:newPlayer({ zoneId = 133, gmLevel = 3 })
        local login = player:login()
        assert(login.succeeded, login.errorName)
        local normal = ids(login.zoneInClientSends, 0x000C)[1]
        assert(normal ~= nil)
        assert(player:completeZoneIn().succeeded)
        player:drainPendingSessionSends()

        for _, active in ipairs({ true, false }) do
            app:setAllSaintsWakeClock(1000, active and 10 or 11, active and 18 or 16)
            app:tickWorld(1000)
            player:drainPendingSessionSends()
            assert(player:sendChat('!setmusic 4 ' .. tostring(normal)).succeeded)
            -- City riding is forbidden. Use the GM command for the dismount fixture.
            local mounted = player:sendChat('!mount chocobo')
            assert(mounted.succeeded, mounted.errorName)
            assert(#ids(mounted.clientSends, 0x0197) == 1, 'GM setup should emit ChocoboGrade')
            -- Static actor 12015 dispatches the client dismount ChocoboRideCommand.
            local dismounted = player:startEvent(player.sessionId, 'commandContent', 0, 0xA0F02EEF)
            assert(dismounted.succeeded, dismounted.errorName)
            local music = ids(dismounted.clientSends, 0x000C)
            assert(#music == 1 and music[1] == (active and 75 or normal))

            app:setAllSaintsWakeClock(2000, active and 11 or 10, active and 16 or 18)
            app:tickWorld(2000)
            music = ids(player:drainPendingSessionSends().clientSends, 0x000C)
            assert(#music == 1 and music[1] == (active and normal or 75))
        end
    end))

    it('activates and releases live residents to their current normal weather', withMode('auto', function()
        local app = bahamut.test.newApplication()
        app:setAllSaintsWakeClock(0, 10, 17)
        app:tickWorld(0)
        assert(app:luaGlobalString('bahamut.events.all_saints_wake.state.phase') == 'off')
        -- Every city zone follows its region's scheduled block; all six regions roll 8002 for block 0.
        local scheduled = { [133] = 8002, [230] = 8002, [155] = 8002, [206] = 8002, [175] = 8002, [209] = 8002 }
        local residents = {}
        local residentZones = {}
        for _, city in ipairs(event.cities) do
            for _, zoneId in ipairs(city.zones) do
                app:setNormalZoneWeather(zoneId, 8004)
                local player = app:newPlayer(
                    {
                        sessionId = 0x7000 + zoneId,
                        zoneId = zoneId,
                        name = 'DecorLive' .. tostring(zoneId),
                    })
                local login = player:login()
                assert(login.succeeded, login.errorName)
                local weather = ids(login.zoneInClientSends, 0x000D)
                assert(#weather == 1 and weather[1] == (scheduled[zoneId] or 8004))
                assert(player:completeZoneIn().succeeded)
                player:drainPendingSessionSends()
                residents[#residents + 1] = player
                residentZones[#residentZones + 1] = zoneId
            end
        end

        app:setAllSaintsWakeClock(1000, 10, 18)
        app:tickWorld(1000)
        assert(app:luaGlobalString('bahamut.events.all_saints_wake.state.phase') ~= 'off')
        for _, player in ipairs(residents) do
            local weather = ids(player:drainPendingSessionSends().clientSends, 0x000D)
            assert(#weather == 1 and weather[1] == 8027)
        end

        for _, city in ipairs(event.cities) do
            for _, zoneId in ipairs(city.zones) do
                app:setNormalZoneWeather(zoneId, 8003)
            end
        end

        app:tickWorld(1001)
        for _, player in ipairs(residents) do
            assert(#ids(player:drainPendingSessionSends().clientSends, 0x000D) == 0)
        end

        app:setAllSaintsWakeClock(2000, 11, 16)
        app:tickWorld(2000)
        assert(app:luaGlobalString('bahamut.events.all_saints_wake.state.phase') == 'off')
        for index, player in ipairs(residents) do
            local weather = ids(player:drainPendingSessionSends().clientSends, 0x000D)
            assert(#weather == 1 and weather[1] == (scheduled[residentZones[index]] or 8003))
        end

        app:tickWorld(2001)
        for _, player in ipairs(residents) do
            assert(#ids(player:drainPendingSessionSends().clientSends, 0x000D) == 0)
        end
    end))

    it('declares stock 8027 and track 75 for all six city zones', function()
        assert(event.weatherId == 8027)
        assert(event.definition().weatherId == 8027)
        assert(event.musicId == 75)
        local expected =
        {
            { 133, 230, 121, 131 },
            { 155, 206, 321, 331 },
            { 175, 209, 421, 431 },
        }
        assert(#event.cities == #expected)
        for index, city in ipairs(event.cities) do
            assert(city.zones[1] == expected[index][1] and city.zones[2] == expected[index][2])
            assert(city.layouts[1] == expected[index][3] and city.layouts[2] == expected[index][4])
        end

        assert(event.evaluate('on', 1, 1, 12))
        assert(not event.evaluate('off', 10, 31, 12))
    end)

    it('applies the production event presentation to arrivals in every city family', withMode('on', function()
        local app = bahamut.test.newApplication()
        local active = app:luaGlobalString('bahamut.events.all_saints_wake.state.phase') ~= 'off'
        assert(active)
        for _, city in ipairs(event.cities) do
            for _, zoneId in ipairs(city.zones) do
                local player = app:newPlayer(
                    {
                        sessionId = 0x5000 + zoneId,
                        zoneId = zoneId,
                        name = 'DecorLua' .. tostring(zoneId),
                    })
                local login = player:login()
                assert(login.succeeded, login.errorName)
                local weather = ids(login.zoneInClientSends, 0x000D)
                local music = ids(login.zoneInClientSends, 0x000C)
                assert(#weather == 1 and #music == 1)
                assert((weather[1] == event.weatherId) == active)
                if active then
                    assert(music[1] == event.musicId)
                end

                local tick = player:advanceWorldTick(1)
                assert(tick.succeeded, tick.errorName)
                assert(#ids(tick.clientSends, 0x000D) == 0)
                assert(#ids(tick.clientSends, 0x000C) == 0)
            end
        end

        local other = app:newPlayer({ sessionId = 0x6000, zoneId = 131, name = 'DecorLuaOther' })
        local login = other:login()
        assert(login.succeeded, login.errorName)
        local weather = ids(login.zoneInClientSends, 0x000D)
        assert(#weather == 1 and weather[1] ~= event.weatherId)
    end))
end)
