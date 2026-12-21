-----------------------------------
-- Spec: GM Skiptutorial Command
-----------------------------------

local ENUMS =
{
    'message_type',
    'aetheryte',
    'class_name',
    'equipment',
    'initial_town',
    'item',
    'quest',
    'tribe',
    'zone',
    'modifier',
    'spawn',
}

local MARKER_VAR = 'gm_instance_tutorial_quest'
local TEXT = { INSTANCE_INTRO = 101, INSTANCE_EXIT_RULE = 102 }

-- Every file loads into its own environment, so the real enums and the real
-- starter and instance data reach the command without touching shared globals.
local function loadInto(env, path)
    local chunk = assert(loadfile(path))
    setfenv(chunk, env)
    return chunk()
end

-- handoffs maps an opener quest id to the nextQuest table its quest declares.
local function loadSkipTutorial(handoffs)
    local worldCalls = {}
    local env = setmetatable({}, { __index = _G })
    env.bahamut = {}
    for _, name in ipairs(ENUMS) do
        loadInto(env, 'scripts/enum/' .. name .. '.lua')
    end

    loadInto(env, 'scripts/data/instance_routes.lua')
    loadInto(env, 'scripts/data/starter_profiles.lua')
    loadInto(env, 'scripts/globals/gm_commands.lua')
    loadInto(env, 'scripts/globals/widgets.lua')
    env.Quest =
    {
        getVarPrefix = function(questId) return 'Quest[' .. questId .. ']' end,
        getByQuestId = function(questId) return { nextQuest = handoffs[questId] } end,
    }
    env.getStaticActor = function(name) return { staticActor = name } end
    env.getWorldManager = function()
        return
        {
            changeZone = function(_self, ...) table.insert(worldCalls, { ... }) end,
        }
    end

    return loadInto(env, 'scripts/commands/gm/skiptutorial.lua'), env, worldCalls
end

-- The opener, next quest, tutorial content area name and declared handoff of one city.
local function cityCases(env)
    local towns, msq = env.bahamut.initialTown, env.bahamut.quest.mainScenario
    return
    {
        limsa =
        {
            town = towns.LIMSA_LOMINSA,
            opener = msq.SHAPELESS_MELODY,
            nextId = msq.TREASURES_OF_THE_MAIN,
            content = 'SimpleContent30002',
            handoff =
            {
                nextQuestId = msq.TREASURES_OF_THE_MAIN,
                x = -1.5,
                y = 2.5,
                z = 3.5,
                rot = 0.5,
                zone = 133,
                nextActor = 'LimsaActor',
                warpIndex = 3,
                nextQuestText = TEXT,
            },
        },
        gridania =
        {
            town = towns.GRIDANIA,
            opener = msq.SUNDERED_SKIES,
            nextId = msq.SOULS_GONE_WILD,
            content = 'SimpleContent30010',
            handoff =
            {
                nextQuestId = msq.SOULS_GONE_WILD,
                x = 67.5,
                y = 4.5,
                z = -1205.5,
                rot = -1.5,
                zone = 155,
                nextActor = 'GridaniaActor',
                warpIndex = 2,
                nextQuestText = TEXT,
            },
        },
        uldah =
        {
            town = towns.ULDAH,
            opener = msq.FLOWERS_FOR_ALL,
            nextId = msq.COURT_IN_THE_SANDS,
            content = 'SimpleContent30079',
            handoff =
            {
                nextQuestId = msq.COURT_IN_THE_SANDS,
                x = -75.5,
                y = 195.5,
                z = 74.5,
                rot = -0.5,
                zone = 175,
                nextActor = 'UldahActor',
                warpIndex = 4,
                nextQuestText = TEXT,
            },
        },
    }
end

-- A caller whose mutators record every call, in order. state sets the town,
-- the held and completed quests, the private area and content group, and the
-- values getCharVar reads.
local function makeCaller(state)
    local messages, calls = {}, {}
    local function record(name)
        return function(_self, ...) table.insert(calls, { name, ... }) end
    end

    local zone =
    {
        contentFinished = function() table.insert(calls, { 'contentFinished' }) end,
    }
    local caller =
    {
        sendMessage = function(_self, messageType, sender, message)
            table.insert(messages, { messageType, sender, message })
        end,
        getInitialTown = function() return state.town end,
        hasCompletedQuest = function(_self, questId)
            return state.completed == questId or state.completedNext == questId
        end,
        getQuest = function(_self, questId)
            if questId == state.nextHeld or (state.held and state.held[questId]) then return {} end
        end,
        getPrivateArea = function() return state.privateArea and { name = state.privateArea, type = 1 } or nil end,
        getContentGroupId = function() return state.contentGroupId or 0 end,
        isReadyForPositionChange = function() return true end,
        getMaxHP = function() return 900 end,
        isEngaged = function() return state.engaged == true end,
        getZone = function() return zone end,
        getCharVar = function(_self, name) return state.vars and state.vars[name] or 0 end,
        sendGameMessage = function(_self, actor, text, messageType)
            table.insert(calls, { 'sendGameMessage', actor, text, messageType })
        end,
        endEvent = record('endEvent'),
        setMod = record('setMod'),
        setHP = record('setHP'),
        sendUserData = record('sendUserData'),
        changeState = record('changeState'),
        setCharVar = record('setCharVar'),
        completeQuest = record('completeQuest'),
        clearVarsWithPrefix = record('clearVarsWithPrefix'),
        addQuest = record('addQuest'),
    }
    return caller, messages, calls
end

local function find(calls, name, first)
    for index, call in ipairs(calls) do
        if call[1] == name and (first == nil or call[2] == first) then
            return index, call
        end
    end
end

local function count(calls, name)
    local total = 0
    for _, call in ipairs(calls) do
        total = total + (call[1] == name and 1 or 0)
    end

    return total
end

describe('GM skiptutorial command', function()
    for cityName in pairs({ limsa = true, gridania = true, uldah = true }) do
        it('hands the ' .. cityName .. ' opener off to the next quest in its private area', function()
            local _, probe = loadSkipTutorial({})
            local city = cityCases(probe)[cityName]
            local command, env, worldCalls = loadSkipTutorial({ [city.opener] = city.handoff })
            local caller, messages, calls = makeCaller({ town = city.town, held = { [city.opener] = true } })

            command.onTrigger(caller)

            local completed = find(calls, 'completeQuest', city.opener)
            local cleared = find(calls, 'clearVarsWithPrefix', 'Quest[' .. city.opener .. ']')
            local added = find(calls, 'addQuest', city.nextId)
            assert(completed ~= nil and cleared ~= nil and added ~= nil, 'the opener should end and the next quest begin')
            assert(completed < cleared and cleared < added, 'the opener completes, clears, then the next quest is granted')
            assert(count(calls, 'addQuest') == 1 and calls[added][3] == nil,
                'the next quest is added as beginNextQuest adds it')

            local move = worldCalls[1]
            assert(#worldCalls == 1 and move[2] == 'PrivateAreaMasterPast' and move[3] == city.handoff.warpIndex
                and move[4] == env.bahamut.spawn.NO_ANIM
                and move[5] == city.handoff.x and move[6] == city.handoff.y and move[7] == city.handoff.z
                and move[8] == city.handoff.rot and move[9] == city.handoff.zone,
                'the caller should move to the declared position in the next quest private area')

            local intro = find(calls, 'sendGameMessage')
            assert(calls[intro][2].staticActor == city.handoff.nextActor, 'the notices come from the next quest actor')
            assert(count(calls, 'sendGameMessage') == 2 and calls[intro][3] == TEXT.INSTANCE_INTRO
                and calls[intro + 1][3] == TEXT.INSTANCE_EXIT_RULE
                and calls[intro][4] == env.bahamut.messageType.SYSTEM,
                'the instance intro and exit rule should be announced as beginNextQuest announces them')

            assert(#messages == 1 and messages[1][1] == env.bahamut.messageType.SYSTEM
                and messages[1][3]:find('Moved to zone ' .. city.handoff.zone, 1, true) ~= nil,
                'the reply should say where the caller went')
        end)
    end

    it('refuses an opener that is already completed', function()
        local _, probe = loadSkipTutorial({})
        local city = cityCases(probe).limsa
        local command, env = loadSkipTutorial({ [city.opener] = city.handoff })
        local caller, messages, calls = makeCaller({ town = city.town, completed = city.opener })

        command.onTrigger(caller)

        assert(#messages == 1 and messages[1][1] == env.bahamut.messageType.SYSTEM_ERROR
            and messages[1][3] == 'Shapeless Melody (110001) is already completed.', messages[1] and messages[1][3])
        assert(#calls == 0, 'a refused call should change nothing')
    end)

    it('clears the tutorial state wherever it is run from', function()
        local _, probe = loadSkipTutorial({})
        local city = cityCases(probe).gridania
        local command, env, worldCalls = loadSkipTutorial({ [city.opener] = city.handoff })
        local caller, _, calls = makeCaller(
            {
                town = city.town,
                held = { [city.opener] = true },
                privateArea = city.content,
                contentGroupId = 7,
                engaged = true,
                vars = { [MARKER_VAR] = city.opener },
            })

        command.onTrigger(caller)

        local modifier = env.bahamut.modifier
        assert(find(calls, 'endEvent') ~= nil, 'an in-flight event should end')
        local setHP = calls[find(calls, 'setHP')]
        assert(setHP[2] == 900, 'the scripted-loss HP pool should be restored')
        local hpLock = calls[find(calls, 'setMod', modifier.MINIMUM_HP_LOCK)]
        assert(hpLock[3] == 0, 'the HP lock should clear')
        local tpLock = calls[find(calls, 'setMod', modifier.MINIMUM_TP_LOCK)]
        assert(tpLock[3] == 0, 'the TP lock should clear')
        assert(find(calls, 'sendUserData', 5) ~= nil and find(calls, 'sendUserData', 7) ~= nil,
            'the tutorial widgets should close and end')
        assert(find(calls, 'changeState', 0) ~= nil, 'the fight state should reset')
        assert(count(calls, 'contentFinished') == 1, 'the tutorial content area should finish')
        local marker = calls[find(calls, 'setCharVar', MARKER_VAR)]
        assert(marker[3] == 0, 'the GM tutorial marker should clear')
        assert(find(calls, 'contentFinished') < find(calls, 'completeQuest')
            and find(calls, 'endEvent') < find(calls, 'contentFinished'),
            'the event ends and the content closes before the quests change')
        assert(#worldCalls == 1, 'the caller should move once')
    end)

    it('leaves the content area alone when run from outside it and refuses other duties', function()
        local _, probe = loadSkipTutorial({})
        local city = cityCases(probe).uldah
        local command, env = loadSkipTutorial({ [city.opener] = city.handoff })

        local caller, _, calls = makeCaller({ town = city.town, held = { [city.opener] = true } })
        command.onTrigger(caller)
        assert(count(calls, 'contentFinished') == 0, 'no content area should be touched when there is none')
        assert(find(calls, 'completeQuest', city.opener) ~= nil, 'the hand-off should still run')

        local busy, messages, busyCalls = makeCaller({ town = city.town, held = { [city.opener] = true }, privateArea = 'SimpleContent30002', contentGroupId = 7 })
        command.onTrigger(busy)
        assert(#messages == 1 and messages[1][1] == env.bahamut.messageType.SYSTEM_ERROR
            and messages[1][3] == 'Leave the duty first.', 'another duty should be refused')
        assert(#busyCalls == 0, 'a refused call should change nothing')
    end)

    it('refuses an opener that is neither held nor completed', function()
        local _, probe = loadSkipTutorial({})
        local city = cityCases(probe).gridania
        local command, env = loadSkipTutorial({ [city.opener] = city.handoff })
        local caller, messages, calls = makeCaller({ town = city.town })

        command.onTrigger(caller)

        assert(#messages == 1 and messages[1][1] == env.bahamut.messageType.SYSTEM_ERROR
            and messages[1][3] == 'Sundered Skies (110005) is not in the journal, so there is no tutorial to skip.',
            messages[1] and messages[1][3])
        assert(#calls == 0, 'a refused call should change nothing')
    end)

    it('does not add a next quest the caller already holds or has completed', function()
        local _, probe = loadSkipTutorial({})
        local city = cityCases(probe).limsa
        local command, _, worldCalls = loadSkipTutorial({ [city.opener] = city.handoff })

        for _, state in ipairs({ { nextHeld = city.nextId }, { completedNext = city.nextId } }) do
            state.town = city.town
            state.held = { [city.opener] = true }
            local caller, messages, calls = makeCaller(state)
            command.onTrigger(caller)
            assert(count(calls, 'addQuest') == 0, 'a second journal entry should not be created')
            assert(find(calls, 'completeQuest', city.opener) ~= nil, 'the opener should still complete')
            assert(messages[1][3]:find(' kept ', 1, true) ~= nil, messages[1][3])
        end

        assert(#worldCalls == 2, 'the caller should still move')
    end)

    it('leaves another city tutorial marker alone', function()
        local _, probe = loadSkipTutorial({})
        local cities = cityCases(probe)
        local command = loadSkipTutorial({ [cities.limsa.opener] = cities.limsa.handoff })
        local caller, _, calls = makeCaller({ town = cities.limsa.town, held = { [cities.limsa.opener] = true }, vars = { [MARKER_VAR] = cities.gridania.opener } })

        command.onTrigger(caller)

        assert(find(calls, 'setCharVar', MARKER_VAR) == nil, 'a marker for a different opener should stay')
    end)

    it('refuses a caller with no starting city', function()
        local command, env = loadSkipTutorial({})
        local caller, messages, calls = makeCaller({ town = 0 })

        command.onTrigger(caller)

        assert(#messages == 1 and messages[1][1] == env.bahamut.messageType.SYSTEM_ERROR
            and messages[1][3] == 'The caller has no starting city.', 'a caller with no town should be refused')
        assert(#calls == 0, 'a refused call should change nothing')
    end)
end)
