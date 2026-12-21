-----------------------------------
-- Spec: GM Quest Command
-----------------------------------

dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/initial_town.lua')
dofile('scripts/enum/quest.lua')

local QUEST_ACTOR_PREFIX = 0xA0F00000
local SUNDERED_SKIES     = 110005
local SOULS_GONE_WILD    = 110006

-- definition, when given, is what Quest.getByQuestId returns for every quest.
-- players maps a name to the world-player handle getPCInWorld returns.
local function loadQuestCommand(definition, players)
    local env = {}
    for _, global in ipairs(
        {
            'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
            'select', 'string', 'table', 'math', 'print', 'assert',
            'setmetatable', 'getmetatable', 'unpack',
        }) do
        env[global] = _G[global]
    end

    env._G                = env
    local worldCalls      = {}
    env.bahamut           =
    {
        actorId = bahamut.actorId,
        messageType = bahamut.messageType,
        nameKey = bahamut.nameKey,
        initialTown = bahamut.initialTown,
        quest = setmetatable({ _byQuestId = {} }, { __index = bahamut.quest }),
        spawn = { ANIM1 = 15 },
        starterProfile =
        {
            towns =
            {
                [bahamut.initialTown.LIMSA_LOMINSA] =
                {
                    questId = bahamut.quest.mainScenario.SHAPELESS_MELODY,
                    zoneId = 193,
                    position = { x = 1.5, y = 2.5, z = 3.5, rotation = 0.5 },
                },
            },
        },
    }
    env.Quest             =
    {
        getVarPrefix = function(questId) return 'Quest[' .. questId .. ']' end,
        getByQuestId = function() return definition end,
    }
    env.getWorldManager   = function()
        return
        {
            changeZone = function(_self, ...) table.insert(worldCalls, { ... }) end,
            getPCInWorld = function(_self, name) return (players or {})[name] end,
        }
    end

    local gmCommandsChunk = assert(loadfile('scripts/globals/gm_commands.lua'))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()

    -- Sundered Skies and Souls Gone Wild are the only registered quests.
    local registered = { [SUNDERED_SKIES] = true, [SOULS_GONE_WILD] = true }
    env.getStaticActorById = function(actorId)
        return registered[actorId - QUEST_ACTOR_PREFIX] and { actorId = actorId } or nil
    end
    env.getStaticActor = function() return nil end

    local chunk = assert(loadfile('scripts/commands/gm/quest.lua'))
    setfenv(chunk, env)
    return chunk(), worldCalls
end

local function idOf(quest)
    if type(quest) == 'table' then
        return quest.actorId - QUEST_ACTOR_PREFIX
    end

    return quest
end

-- A caller whose mutators record every call. held maps quest ids to handles.
local function makeCaller(options)
    options = options or {}
    local held, completed = options.held or {}, options.completed or {}
    local messages, calls = {}, {}
    local function record(name)
        return function(_self, quest, extra)
            table.insert(calls, { name, idOf(quest), extra })
        end
    end

    local caller =
    {
        actorId = 1,
        sendMessage = function(_self, messageType, sender, message)
            table.insert(messages, { messageType, sender, message })
        end,
        getName = function() return 'Caller' end,
        getCursorTarget = function() return options.cursorTarget end,
        getInitialTown = function() return options.town end,
        getContentGroupId = function() return options.contentGroupId or 0 end,
        getQuest = function(_self, questId) return held[questId] end,
        hasCompletedQuest = function(_self, questId) return completed[questId] == true end,
        addQuest = record('addQuest'),
        completeQuest = record('completeQuest'),
        abandonQuest = record('abandonQuest'),
        removeCompletedQuest = record('removeCompletedQuest'),
        clearVarsWithPrefix = function(_self, prefix) table.insert(calls, { 'clearVarsWithPrefix', prefix }) end,
        getCharVar = function() return 0 end,
        setCharVar = function() end,
    }
    return caller, messages, calls
end

-- A held quest at phase 3 with flag 5 set and counter 2 at 7. Writes land in
-- the returned list.
local function makeHeldQuest()
    local writes = {}
    local quest =
    {
        getPhase = function() return 3 end,
        getQuestFlag = function(_self, bit) return bit == 5 end,
        getCounter = function(_self, index) return index == 2 and 7 or 0 end,
        setQuestFlag = function(_self, bit, value) table.insert(writes, { 'flag', bit, value }) end,
        setCounter = function(_self, index, value) table.insert(writes, { 'counter', index, value }) end,
    }
    return quest, writes
end

-- Another player on this map process, holding Sundered Skies when state is
-- given: phase 4, flags 0x28 (bits 3 and 5) and counters 0 to 3 as an array.
-- Every call that must not reach it is recorded in reads and writes.
local function makeOther(state)
    local reads, writes = {}, {}
    local other =
    {
        actorId = 7,
        getName = function() return 'Limsa Test' end,
        getQuestState = function(_self, questId)
            table.insert(reads, questId)
            return questId == SUNDERED_SKIES and state or nil
        end,
        setQuestFlag = function(_self, questId, index, value) table.insert(writes, { 'flag', questId, index, value }) end,
        setQuestCounter = function(_self, questId, index, value)
            table.insert(writes, { 'counter', questId, index, value })
        end,
    }
    return other, reads, writes
end

local heldState = { phase = 4, flags = 0x28, counters = { 0, 9, 0, 0 } }

-- A selected target that fails on any quest access.
local function makeStrictCursorTarget()
    local touched = {}
    local function touch(name)
        return function() table.insert(touched, name) end
    end

    return
        {
            actorId = 2,
            getName = function() return 'Selected' end,
            getQuest = touch('getQuest'),
            getQuestState = touch('getQuestState'),
            setQuestFlag = touch('setQuestFlag'),
            setQuestCounter = touch('setQuestCounter'),
        }, touched
end

local function clear(list)
    for key in pairs(list) do
        list[key] = nil
    end
end

local function assertUsageError(messages, text, usage)
    assert(#messages == 2, 'a usage error should send the sentence and the usage line')
    assert(messages[1][1] == bahamut.messageType.SYSTEM_ERROR, 'usage errors use the error channel')
    assert(messages[1][3]:find(text, 1, true) ~= nil, 'usage sentence mismatch: ' .. messages[1][3])
    assert(messages[2][3]:find('Usage: !' .. usage, 1, true) == 1, 'usage line mismatch: ' .. messages[2][3])
end

describe('GM quest command', function()
    describe('status', function()
        it('reports a quest by underscored name, spaced name and id', function()
            local command = loadQuestCommand()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = {} } })

            command.onTrigger(caller, 'Sundered_skies')
            command.onTrigger(caller, 'sundered skies')
            command.onTrigger(caller, '110005')

            assert(#messages == 3, 'each lookup should send one message')
            for _, message in ipairs(messages) do
                assert(message[1] == bahamut.messageType.SYSTEM and
                    message[3] == 'Quest Sundered Skies (110005) is active.',
                    'status mismatch: ' .. message[3])
            end
        end)

        it('reports completed before available', function()
            local command = loadQuestCommand()
            local caller, messages = makeCaller({ completed = { [SOULS_GONE_WILD] = true } })

            command.onTrigger(caller, 'Souls_Gone_Wild')
            command.onTrigger(caller, 'Sundered_Skies')

            assert(messages[1][3] == 'Quest Souls Gone Wild (110006) is completed.', messages[1][3])
            assert(messages[2][3] == 'Quest Sundered Skies (110005) is available.', messages[2][3])
        end)

        it('names the rejected quest and the usage line for an unknown name or an empty command', function()
            local command = loadQuestCommand()
            local caller, messages = makeCaller()
            local usage = 'quest <quest> | add <quest>'

            command.onTrigger(caller, 'No_Such_Quest')
            assertUsageError(messages, 'Unknown quest "No_Such_Quest".', usage)

            clear(messages)
            command.onTrigger(caller, nil)
            assertUsageError(messages, 'A quest name or id, or a verb, is required.', usage)
        end)
    end)

    describe('add, complete and remove', function()
        it('pass the resolved quest to the matching player call', function()
            local command = loadQuestCommand()
            local caller, messages, calls = makeCaller({ held = { [SUNDERED_SKIES] = {} } })

            command.onTrigger(caller, 'add Sundered_skies')
            command.onTrigger(caller, 'complete sundered skies')
            command.onTrigger(caller, 'remove 110005')

            assert(#calls == 3, 'each verb should reach the player once')
            assert(calls[1][1] == 'addQuest' and calls[1][2] == SUNDERED_SKIES, 'add mismatch')
            assert(calls[2][1] == 'completeQuest' and calls[2][2] == SUNDERED_SKIES, 'complete mismatch')
            assert(calls[3][1] == 'abandonQuest' and calls[3][2] == SUNDERED_SKIES, 'remove mismatch')
            assert(messages[1][3] == 'Added quest Sundered Skies (110005).', messages[1][3])
            assert(messages[2][3] == 'Completed quest Sundered Skies (110005).', messages[2][3])
            assert(messages[3][3] == 'Removed quest Sundered Skies (110005).', messages[3][3])
        end)

        it('refuses to complete a quest that is not in the journal', function()
            local command = loadQuestCommand()
            local caller, messages, calls = makeCaller()

            command.onTrigger(caller, 'complete sundered skies')

            assert(#calls == 0, 'an unheld quest should not reach the player')
            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] ==
                'Quest Sundered Skies (110005) is not in the journal. Use !quest add first.',
                'refusal mismatch: ' .. tostring(messages[1] and messages[1][3]))
        end)

        it('refuses to remove a quest that is not in the journal', function()
            local command = loadQuestCommand()
            local caller, messages, calls = makeCaller()

            command.onTrigger(caller, 'remove sundered skies')

            assert(#calls == 0, 'an unheld quest should not reach the player')
            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Quest Sundered Skies (110005) is not in the journal.',
                'refusal mismatch: ' .. tostring(messages[1] and messages[1][3]))
        end)

        it('refuse an unknown or missing quest without an operation', function()
            local command = loadQuestCommand()
            local caller, messages, calls = makeCaller()

            for _, verb in ipairs({ 'add', 'complete', 'remove' }) do
                clear(messages)
                command.onTrigger(caller, verb .. ' No_Such_Quest')
                assertUsageError(messages, 'Unknown quest "No_Such_Quest".', 'quest ' .. verb .. ' <quest name or id>')

                clear(messages)
                command.onTrigger(caller, verb)
                assertUsageError(messages, 'A quest name or id is required.', 'quest ' .. verb .. ' <quest name or id>')
            end

            assert(#calls == 0, 'refused input should not reach the player')
        end)
    end)

    describe('reset', function()
        it('clears an active quest and a completed quest', function()
            local command = loadQuestCommand()
            local caller, messages, calls = makeCaller(
                { held = { [SUNDERED_SKIES] = {} }, completed = { [SOULS_GONE_WILD] = true } })

            command.onTrigger(caller, 'reset Sundered_skies')
            command.onTrigger(caller, 'reset 110006')

            assert(calls[1][1] == 'abandonQuest' and calls[1][2] == SUNDERED_SKIES, 'active reset should abandon')
            assert(calls[2][1] == 'clearVarsWithPrefix' and calls[2][2] == 'Quest[110005]', 'active reset clears vars')
            assert(calls[3][1] == 'removeCompletedQuest' and calls[3][2] == SOULS_GONE_WILD,
                'completed reset should remove the completion row')
            assert(messages[1][3] == 'Reset quest Sundered Skies (110005) (was active).', messages[1][3])
            assert(messages[2][3] == 'Reset quest Souls Gone Wild (110006) (was completed).', messages[2][3])
        end)

        it('re-adds the quest at phase 0 and refuses a phase above 0 without a script', function()
            local command = loadQuestCommand()
            local caller, messages, calls = makeCaller()

            command.onTrigger(caller, 'reset sundered skies 0')
            assert(calls[#calls][1] == 'addQuest' and calls[#calls][2] == SUNDERED_SKIES and calls[#calls][3] == true,
                'a phase should re-add the quest silently')
            assert(messages[1][3] == 'Reset quest Sundered Skies (110005) (was not held) and requested it at phase 0.',
                messages[1][3])

            clear(messages)
            command.onTrigger(caller, 'reset 110005 5')
            assert(messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Quest 110005 has no script, so it can only be granted at phase 0.',
                'a missing script should refuse the phase')
        end)

        it('clears a held quest in place and reports the transition result', function()
            local specs = {}
            local result = 'applied'
            local definition =
            {
                questId = SUNDERED_SKIES,
                clearQuestData = function() end,
                transition = function(_self, _player, spec)
                    table.insert(specs, spec)
                    return result
                end,
            }
            local command = loadQuestCommand(definition)
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = {} } })
            local varWrites = {}
            caller.setCharVar = function(_self, name, value) table.insert(varWrites, { name, value }) end

            command.onTrigger(caller, 'reset 110005 5')
            assert(messages[1][1] == bahamut.messageType.SYSTEM and
                messages[1][3] == 'Reset quest Sundered Skies (110005) (was active) and requested it at phase 5.',
                messages[1][3])
            assert(specs[1].milestone == 'gm:questreset' and specs[1].prog.to == 5, 'the reset names its milestone')

            -- The clear is native, so a marker the last reset left behind does not
            -- change the milestone and the reset writes no Prog of its own.
            clear(messages)
            caller.getCharVar = function(_self, name)
                return name == 'Quest[110005]Milestone:gm:questreset' and 1 or 0
            end
            command.onTrigger(caller, 'reset 110005 5')
            assert(specs[2].milestone == 'gm:questreset', 'a set marker should not change the milestone')
            assert(#varWrites == 0, 'the reset should leave Prog to the clear and the transition')

            clear(messages)
            result = 'alreadyApplied'
            command.onTrigger(caller, 'reset 110005 5')
            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Quest 110005 was cleared but could not be set to phase 5 (alreadyApplied).',
                'a refused transition should be reported: ' .. messages[1][3])
        end)

        it('refuses a bad phase, an unknown quest and a phase for all', function()
            local command = loadQuestCommand()
            local caller, messages, calls = makeCaller()
            local usage = 'quest reset <quest name or id | all> [phase]'

            command.onTrigger(caller, 'reset 110005 70000')
            assertUsageError(messages, 'Phase must be a whole number from 0 to 65535 (got "70000").', usage)

            clear(messages)
            command.onTrigger(caller, 'reset No_Such_Quest')
            assertUsageError(messages, 'Unknown quest "No_Such_Quest".', usage)

            clear(messages)
            command.onTrigger(caller, 'reset all 3')
            assertUsageError(messages, 'all does not take a phase.', usage)

            clear(messages)
            command.onTrigger(caller, 'reset')
            assertUsageError(messages, 'A quest name or id, or all, is required.', usage)
            assert(#calls == 0, 'refused input should not reach the player')
        end)

        it('resets every held or completed quest for all', function()
            local command = loadQuestCommand()
            local caller, messages, calls = makeCaller(
                { held = { [SUNDERED_SKIES] = {} }, completed = { [SOULS_GONE_WILD] = true } })

            command.onTrigger(caller, 'reset all')

            assert(messages[1][3] == 'Reset 2 quests.', messages[1][3])
            assert(calls[1][1] == 'abandonQuest' and calls[1][2] == SUNDERED_SKIES, 'all should reset the held quest')
            assert(calls[3][1] == 'removeCompletedQuest' and calls[3][2] == SOULS_GONE_WILD,
                'all should reset the completed quest')
        end)

        it('resets a city main scenario and replays its opener for reset msq', function()
            local command, worldCalls = loadQuestCommand()
            local caller, messages, calls = makeCaller({ town = bahamut.initialTown.LIMSA_LOMINSA })

            command.onTrigger(caller, 'reset msq')

            local readd = calls[#calls]
            assert(readd[1] == 'addQuest' and readd[2] == bahamut.quest.mainScenario.SHAPELESS_MELODY and
                readd[3] == true, 'the opener should be re-added silently')
            assert(#worldCalls == 1 and worldCalls[1][2] == nil and worldCalls[1][3] == 0 and
                worldCalls[1][4] == 15 and worldCalls[1][5] == 1.5 and worldCalls[1][9] == 193,
                'the caller should move to the opener start in its public zone')
            assert(messages[1][3]:find('Cleared 0 limsa main scenario quests and requested quest 110001 again.', 1, true) == 1,
                messages[1][3])
        end)

        it('names the city for reset msq and refuses an unknown city or a duty', function()
            local command, worldCalls = loadQuestCommand()
            local caller, messages = makeCaller()

            command.onTrigger(caller, 'reset msq Limsa Lominsa')
            assert(messages[1][3]:find('Cleared 0 limsa', 1, true) == 1, messages[1][3])

            clear(messages)
            command.onTrigger(caller, 'reset msq Ishgard')
            assertUsageError(messages, 'Unknown city "Ishgard".', 'quest reset msq [gridania | limsa | uldah]')

            local busyCaller, busyMessages = makeCaller({ contentGroupId = 7 })
            command.onTrigger(busyCaller, 'reset msq limsa')
            assert(busyMessages[1][3] == 'Leave the duty first.', busyMessages[1][3])
            assert(#worldCalls == 1, 'only the first reset should move the caller')
        end)
    end)

    describe('get', function()
        it('reads the phase, a flag and a counter of a held quest', function()
            local command = loadQuestCommand()
            local quest = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest } })

            command.onTrigger(caller, 'get 110005 phase')
            command.onTrigger(caller, 'get Sundered_skies flag5')
            command.onTrigger(caller, 'get 110005 Flag6')
            command.onTrigger(caller, 'get 110005 counter2')

            local expected =
            {
                "Caller's quest Sundered Skies (110005) phase: 3",
                "Caller's quest Sundered Skies (110005) flag5: 1",
                "Caller's quest Sundered Skies (110005) flag6: 0",
                "Caller's quest Sundered Skies (110005) counter2: 7",
            }
            assert(#messages == 4, 'each read should send one message')
            for i, text in ipairs(expected) do
                assert(messages[i][1] == bahamut.messageType.SYSTEM and messages[i][3] == text,
                    'get output mismatch: ' .. messages[i][3])
            end
        end)

        it('refuses a quest the caller does not hold', function()
            local command = loadQuestCommand()
            local caller, messages = makeCaller()

            command.onTrigger(caller, 'get 110005 phase')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Caller does not hold quest Sundered Skies (110005).',
                'an unheld quest should be refused on the error channel')
        end)

        it('refuses an unknown quest, a bad field and missing tokens', function()
            local command = loadQuestCommand()
            local quest = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest } })
            local usage = 'quest get <quest> <field: phase|flag0-flag31|counter0-counter3> [player]'

            command.onTrigger(caller, 'get 999 phase')
            assertUsageError(messages, 'Unknown quest "999".', usage)

            for _, field in ipairs({ 'flag32', 'counter4', 'prog', 'flag' }) do
                clear(messages)
                command.onTrigger(caller, 'get 110005 ' .. field)
                assertUsageError(messages, 'Field must be phase, flag0 to flag31, or counter0 to counter3', usage)
            end

            for _, text in ipairs({ 'get', 'get 110005' }) do
                clear(messages)
                command.onTrigger(caller, text)
                assertUsageError(messages, 'A quest and a field are required.', usage)
            end
        end)

        it('reads the phase, a flag and a counter of another player', function()
            local other, reads = makeOther(heldState)
            local command = loadQuestCommand(nil, { ['Limsa Test'] = other })
            local cursorTarget, touched = makeStrictCursorTarget()
            local quest = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest }, cursorTarget = cursorTarget })

            command.onTrigger(caller, 'get 110005 phase Limsa Test')
            command.onTrigger(caller, 'get 110005 flag3 Limsa Test')
            command.onTrigger(caller, 'get 110005 flag4 Limsa Test')
            command.onTrigger(caller, 'get 110005 flag5 Limsa Test')
            command.onTrigger(caller, 'get Sundered_skies counter1 Limsa Test')
            command.onTrigger(caller, 'get 110005 counter0 Limsa Test')

            local expected =
            {
                "Limsa Test's quest Sundered Skies (110005) phase: 4",
                "Limsa Test's quest Sundered Skies (110005) flag3: 1",
                "Limsa Test's quest Sundered Skies (110005) flag4: 0",
                "Limsa Test's quest Sundered Skies (110005) flag5: 1",
                "Limsa Test's quest Sundered Skies (110005) counter1: 9",
                "Limsa Test's quest Sundered Skies (110005) counter0: 0",
            }
            assert(#messages == #expected, 'each read should send one message')
            for i, text in ipairs(expected) do
                assert(messages[i][1] == bahamut.messageType.SYSTEM and messages[i][3] == text,
                    'named get output mismatch: ' .. messages[i][3])
            end

            assert(#reads == #expected and #touched == 0, 'only the named player should be read')
        end)

        it('refuses another player who does not hold the quest', function()
            local other = makeOther(nil)
            local command = loadQuestCommand(nil, { ['Limsa Test'] = other })
            local quest = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest } })

            command.onTrigger(caller, 'get 110005 phase Limsa Test')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Limsa Test does not hold quest Sundered Skies (110005).',
                'an unheld quest should name the target: ' .. messages[1][3])
        end)

        it('refuses a player who is not on this map process', function()
            local command = loadQuestCommand()
            local quest = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest } })

            command.onTrigger(caller, 'get 110005 phase Nobody Here')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Nobody Here is not on this map process.',
                'an unknown player should be a state refusal: ' .. messages[1][3])
        end)

        it('reads the caller when the caller names themself', function()
            local quest = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest } })
            local command = loadQuestCommand(nil, { Caller = caller })

            command.onTrigger(caller, 'get 110005 phase Caller')

            assert(#messages == 1 and messages[1][3] == "Caller's quest Sundered Skies (110005) phase: 3",
                'a caller named explicitly should read through the live handle: ' .. messages[1][3])
        end)
    end)

    describe('set', function()
        it('requests a flag and a counter change on a held quest', function()
            local command = loadQuestCommand()
            local quest, writes = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest } })

            command.onTrigger(caller, 'set 110005 flag5 0')
            command.onTrigger(caller, 'set Sundered_skies flag31 1')
            command.onTrigger(caller, 'set 110005 counter3 65535')

            assert(#writes == 3, 'each request should reach the quest handle once')
            assert(writes[1][1] == 'flag' and writes[1][2] == 5 and writes[1][3] == false, 'flag clear mismatch')
            assert(writes[2][1] == 'flag' and writes[2][2] == 31 and writes[2][3] == true, 'flag set mismatch')
            assert(writes[3][1] == 'counter' and writes[3][2] == 3 and writes[3][3] == 65535, 'counter mismatch')
            assert(messages[1][1] == bahamut.messageType.SYSTEM and
                messages[3][3] == 'Requested quest Sundered Skies (110005) counter3 = 65535 for Caller.',
                'set result mismatch: ' .. messages[3][3])
        end)

        it('refuses the phase field and points at reset', function()
            local command = loadQuestCommand()
            local quest, writes = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest } })

            command.onTrigger(caller, 'set 110005 phase 2')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3]:find('!quest reset', 1, true) ~= nil,
                'phase should be refused with a pointer to quest reset')
            assert(#writes == 0, 'a refused phase should not reach the quest handle')
        end)

        it('refuses a quest the caller does not hold', function()
            local command = loadQuestCommand()
            local caller, messages = makeCaller()

            command.onTrigger(caller, 'set 110005 flag1 1')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Caller does not hold quest Sundered Skies (110005).',
                'an unheld quest should be refused on the error channel')
        end)

        it('refuses an unknown quest, out-of-range input and missing tokens', function()
            local command = loadQuestCommand()
            local quest, writes = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest } })
            local usage = 'quest set <quest> <field: flag0-flag31|counter0-counter3> <value> [player]'

            command.onTrigger(caller, 'set 999 flag1 1')
            assertUsageError(messages, 'Unknown quest "999".', usage)

            local fieldError = 'Field must be flag0 to flag31 or counter0 to counter3'
            local counterError = 'A counter value must be a whole number from 0 to 65535'
            local cases =
            {
                { 'set 110005 flag32 1',       fieldError },
                { 'set 110005 counter4 1',     fieldError },
                { 'set 110005 flag1 2',        'A flag value must be a whole number from 0 to 1' },
                { 'set 110005 counter1 65536', counterError },
                { 'set 110005 counter1 -1',    counterError },
                { 'set 110005 counter1 x',     counterError },
                { 'set 110005 counter1',       'A quest, a field and a value are required.' },
                { 'set 110005',                'A quest, a field and a value are required.' },
            }
            for _, case in ipairs(cases) do
                clear(messages)
                command.onTrigger(caller, case[1])
                assertUsageError(messages, case[2], usage)
            end

            assert(#writes == 0, 'refused input should not reach the quest handle')
        end)

        it('requests a flag and a counter change on another player and never the caller', function()
            local other, _reads, otherWrites = makeOther(heldState)
            local command = loadQuestCommand(nil, { ['Limsa Test'] = other })
            local cursorTarget, touched = makeStrictCursorTarget()
            local quest, writes = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest }, cursorTarget = cursorTarget })

            command.onTrigger(caller, 'set 110005 flag5 0 Limsa Test')
            command.onTrigger(caller, 'set Sundered_skies flag31 1 Limsa Test')
            command.onTrigger(caller, 'set 110005 counter3 65535 Limsa Test')

            assert(#otherWrites == 3, 'each request should reach the named player once')
            assert(otherWrites[1][1] == 'flag' and otherWrites[1][2] == SUNDERED_SKIES and otherWrites[1][3] == 5 and
                otherWrites[1][4] == false, 'flag clear mismatch')
            assert(otherWrites[2][1] == 'flag' and otherWrites[2][3] == 31 and otherWrites[2][4] == true,
                'flag set mismatch')
            assert(otherWrites[3][1] == 'counter' and otherWrites[3][3] == 3 and otherWrites[3][4] == 65535,
                'counter mismatch')
            assert(#writes == 0 and #touched == 0, 'the caller and selected target should not be written')
            assert(messages[1][1] == bahamut.messageType.SYSTEM and
                messages[3][3] == 'Requested quest Sundered Skies (110005) counter3 = 65535 for Limsa Test.',
                'named set result mismatch: ' .. messages[3][3])
        end)

        it('writes the caller, not the selected target, when no player is named', function()
            local command = loadQuestCommand()
            local cursorTarget, touched = makeStrictCursorTarget()
            local quest, writes = makeHeldQuest()
            local caller = makeCaller({ held = { [SUNDERED_SKIES] = quest }, cursorTarget = cursorTarget })

            command.onTrigger(caller, 'set 110005 flag1 1')

            assert(#writes == 1 and #touched == 0, 'a write without a name should act on the caller only')
        end)

        it('refuses the phase field for another player', function()
            local other, _reads, otherWrites = makeOther(heldState)
            local command = loadQuestCommand(nil, { ['Limsa Test'] = other })
            local caller, messages = makeCaller()

            command.onTrigger(caller, 'set 110005 phase 2 Limsa Test')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3]:find('!quest reset', 1, true) ~= nil,
                'phase should be refused with a pointer to quest reset')
            assert(#otherWrites == 0, 'a refused phase should not reach the named player')
        end)

        it('refuses another player who does not hold the quest', function()
            local other, _reads, otherWrites = makeOther(nil)
            local command = loadQuestCommand(nil, { ['Limsa Test'] = other })
            local caller, messages = makeCaller()

            command.onTrigger(caller, 'set 110005 flag1 1 Limsa Test')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Limsa Test does not hold quest Sundered Skies (110005).',
                'an unheld quest should name the target: ' .. messages[1][3])
            assert(#otherWrites == 0, 'a refused write should not reach the named player')
        end)

        it('refuses a player who is not on this map process', function()
            local command = loadQuestCommand()
            local quest, writes = makeHeldQuest()
            local caller, messages = makeCaller({ held = { [SUNDERED_SKIES] = quest } })

            command.onTrigger(caller, 'set 110005 flag1 1 Nobody Here')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Nobody Here is not on this map process.',
                'an unknown player should be a state refusal: ' .. messages[1][3])
            assert(#writes == 0, 'a refused player should not write the caller')
        end)
    end)
end)
