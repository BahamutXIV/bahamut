-----------------------------------
-- MSQ Test Sandbox
-----------------------------------

if bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript then
    return bahamut.test.msq
end

dofile('scripts/enum/message_type.lua')
-- loadFixtureScript's dofile runs in this file's env, not the calling spec's.
dofile('scripts/utils/geometry.lua')

bahamut = bahamut or {}
bahamut.test = bahamut.test or {}
bahamut.test.msq = bahamut.test.msq or {}
dofile('scripts/enum/music.lua')

if not (bahamut.test.questScene and bahamut.test.questScene.install) then
    dofile('scripts/tests/helpers/quest_sandbox.lua')
end

-- Sandbox players must not share a character: a registry keyed on the owning
-- character would otherwise let one spec's flush satisfy another spec's mark.
local nextSandboxCharacterId = 0x100
local function claimSandboxCharacterId()
    nextSandboxCharacterId = nextSandboxCharacterId + 1
    return nextSandboxCharacterId
end

-- The startup loader stamps quest source paths so a fixture can reload one
-- quest without colliding with the live dispatch entries.  Keep that same
-- ownership rule for pure-Lua fixtures that call dofile directly.
local function clearUnstampedDispatchEntries(registry)
    if not registry then
        return
    end

    for zoneId, byNpc in pairs(registry) do
        for foldedName, bucket in pairs(byNpc) do
            local kept = {}
            for _, entry in ipairs(bucket) do
                if entry._source ~= nil then
                    kept[#kept + 1] = entry
                end
            end

            if #kept == 0 then
                byNpc[foldedName] = nil
            else
                byNpc[foldedName] = kept
            end
        end

        local hasEntries = false
        for _ in pairs(byNpc) do
            hasEntries = true
            break
        end

        if not hasEntries then
            registry[zoneId] = nil
        end
    end
end

local function loadFixtureScript(path)
    local previous = bahamut._currentLoadingFile
    bahamut._currentLoadingFile = path
    if bahamut.questDispatch and bahamut.questDispatch.clearFromSource then
        -- Some focused dispatch fixtures load chunks directly and therefore
        -- leave registrations without a source stamp.  They cannot be
        -- removed by clearFromSource(path), so discard only those unowned
        -- entries before reloading a stamped fixture.
        clearUnstampedDispatchEntries(bahamut.questDispatch._sections)
        clearUnstampedDispatchEntries(bahamut.questDispatch._offers)
        bahamut.questDispatch.clearFromSource(path)
    end

    if bahamut.quest and bahamut.quest.clearFromSource then
        bahamut.quest.clearFromSource(path)
    end

    if bahamut.director and bahamut.director.clearFromSource then
        bahamut.director.clearFromSource(path)
    end

    local ok, result = pcall(dofile, path)
    bahamut._currentLoadingFile = previous
    assert(ok, result)
    return result
end

bahamut.test.msq.loadFixtureScript = loadFixtureScript

local function loadTutorial(env)
    if env.bahamut.tutorial ~= nil then
        return
    end

    env.Director = { new = function() return {} end }
    local teleportData = assert(loadfile('scripts/data/teleports.lua'))
    setfenv(teleportData, env)
    teleportData()
    local teleports = assert(loadfile('scripts/globals/teleports.lua'))
    setfenv(teleports, env)
    teleports()
    local chunk, err = loadfile('scripts/globals/tutorial.lua')
    assert(chunk, 'failed to load tutorial helper: ' .. tostring(err))
    setfenv(chunk, env)
    chunk()
end

-- Both sandboxes stand in for the same host surface, so the pieces below are
-- declared once and installed by each. A director file and a quest file differ
-- only in which callbacks they set, never in what the host offers them.
local sandboxGlobals =
{
    'pairs',
    'ipairs',
    'tostring',
    'tonumber',
    'type',
    'next',
    'select',
    'string',
    'table',
    'math',
    'coroutine',
    'print',
    'error',
    'assert',
    'pcall',
    'xpcall',
    'setmetatable',
    'getmetatable',
    'rawget',
    'rawset',
    'rawequal',
    'unpack',
}

-- Enum members resolve against the loaded enum tables, so a quest file may
-- name any zone, ENpc, or marker without the sandbox listing it. A member no
-- enum carries is an error at the read, not a stand-in, so a misspelled name
-- fails where it is written. Seeded entries are synthetic declarations the
-- loaded enum lacks; optional lists names that may answer nil, such as module
-- methods a script defines itself.
local function enumStub(name, seeded, optional)
    local allowed = {}
    for _, member in ipairs(optional or {}) do
        allowed[member] = true
    end

    return setmetatable(seeded,
        {
            __index = function(_, key)
                local loaded = rawget(bahamut, name)
                local value = loaded ~= nil and loaded[key] or nil
                if value ~= nil or allowed[key] then
                    return value
                end

                error(string.format('bahamut.%s.%s is not a member of the loaded enum', name, tostring(key)), 2)
            end,
        })
end

-- Quest module methods are not enum members; the sandbox forwards whichever
-- the loaded module defines and answers nil for the rest.
local questModuleMembers =
{
    '_byName',
    '_byQuestId',
    '_levelReqById',
    'beginCompletion',
    'clearCompletions',
    'clearFromSource',
    'endCompletion',
    'isSameRun',
    'noticeKickerVar',
    'progReader',
    'refreshENpcs',
    'resetCompletions',
    'tutorialHook',
}

local function makeSandboxBahamut()
    return
    {
        questPriority =
        {
            FALLBACK = 1,
            DEFAULT = 10,
            OFFER = 20,
            ACTIVE = 50,
        },
        zone = enumStub('zone',
            {
                CENTRAL_SHROUD = 150,
                GRIDANIA = 155,
                ULDAH = 175,
                ULDAH_209 = 209,
                CENTRAL_THANALAN = 170,
                MARKET_WARDS = 134,
                MARKET_WARDS_180 = 180,
                LOWER_LA_NOSCEA = 128,
                LIMSA_LOMINSA = 133,
                RHOTANO_SEA_193 = 193,
                LIMSA_LOMINSA_230 = 230,
            }),
        quest = enumStub('quest',
            {
                mainScenario =
                {
                    SHAPELESS_MELODY = 110001,
                    TREASURES_OF_THE_MAIN = 110002,
                    SOULS_GONE_WILD = 110006,
                    FLOWERS_FOR_ALL = 110009,
                    COURT_IN_THE_SANDS = 110010,
                    SUNDERED_SKIES = 110005,
                },
                -- Completion provenance is recorded by the real framework, so a
                -- sandboxed quest threads it exactly as production does.
                armCompletion = bahamut.quest.armCompletion,
                takeCompletion = bahamut.quest.takeCompletion,
            }, questModuleMembers),
        enpcClass = enumStub('enpcClass', {}),
        -- Battle NPC ids are roster rows the engine resolves, so the real
        -- enum answers here.
        battleNpcSpawn = enumStub('battleNpcSpawn', {}),
        spawn = bahamut.spawn,
        -- The real enum table: converted scripts read message channels at
        -- run time, and the values are wire vocabulary, not test knobs.
        messageType = bahamut.messageType,
        gameMessage = bahamut.gameMessage,
        musicSong = bahamut.musicSong,
        uiText = bahamut.uiText,
        questText = bahamut.questText,
        displayName = bahamut.displayName,
        questIcon = enumStub('questIcon',
            { NONE = 0, MAP = 1, PLATE = 2, HIDE = 3 }),
        questGraphic = enumStub('questGraphic',
            { NONE = 0x0, AVAILABLE = 0x2, COMPLETE = 0x4 }),
        journalMarker = enumStub('journalMarker', {}),
    }
end

local function makeSandboxEnv(rec)
    local env = {}
    env._G = env
    for _, name in ipairs(sandboxGlobals) do
        env[name] = _G[name]
    end

    env.waitForSignal = function(signal)
        table.insert(rec.signals, signal)
        return coroutine.yield('_WAIT_SIGNAL', signal)
    end
    env.waitForSignalOr = function(signal, alternateSignal)
        table.insert(rec.signals, signal)
        return coroutine.yield('_WAIT_SIGNAL',
            {
                signal = signal,
                alternateSignal = alternateSignal,
            })
    end
    env.wait = function(seconds)
        table.insert(rec.waits, seconds)
        return coroutine.yield('_WAIT_TIME', seconds)
    end
    env.callClientFunction = function(player, fname, ...)
        local args = { ... }
        local label = tostring(fname)
        if fname == 'delegateEvent' and args[3] then
            label = label .. ':' .. tostring(args[3])
        end

        table.insert(rec.calls, 'callClientFunction:' .. label)
        return coroutine.yield('_WAIT_EVENT', player)
    end
    env.kickEventContinue = function(player, _actor, trigger, ...)
        table.insert(rec.calls, 'kickEventContinue:' .. tostring(trigger))
        return coroutine.yield('_WAIT_EVENT', player)
    end

    env.bahamut = makeSandboxBahamut()
    return env
end

-- Production hands out a fresh handle per lookup, so the sandbox does too; the
-- shared record behind it keeps the assertions unchanged.
local function freshQuestHandle(rec, mockQuest, id)
    return setmetatable(
        { characterId = rec.characterId, questId = id },
        { __index = mockQuest })
end

-- The quest definition a sandboxed file writes. Named-flag resolution and the
-- completion shorthand borrow the real definition surface rather than
-- re-deriving bits or provenance here, so a converted file drives the
-- production derivations in either sandbox.
local function installMockQuest(mockQuest, rec)
    mockQuest.sections = {}
    mockQuest.offers = {}
    -- A converted quest file writes its npc-linkshell flow and its after-warp
    -- director as plain declaration literals (quest.npcLsFlow,
    -- quest.afterWarpDirector), which only the real Quest.__newindex knows how
    -- to consume. Every other key stays a plain field, so
    -- the hand-written sections/offers/phases stand-ins below are unaffected.
    setmetatable(mockQuest,
        {
            __newindex = function(t, key, value)
                if key == 'npcLsFlow' or key == 'afterWarpDirector' then
                    Quest.__newindex(t, key, value)
                else
                    rawset(t, key, value)
                end
            end,
        })
    -- The declaration-consumed methods a converted quest file calls at load
    -- or dispatch time are borrowed from the real surface; they only close
    -- over self:transition/self:progressEvent/activeQuest:updateENpcs, which
    -- this sandbox already stubs below.
    mockQuest.advance = Quest.advance
    mockQuest.advanceHandler = Quest.advanceHandler
    mockQuest.crowdEvent = Quest.crowdEvent
    mockQuest.beginNextQuest = Quest.beginNextQuest
    mockQuest.kickNoticeDirector = Quest.kickNoticeDirector
    mockQuest.isUntaken = Quest.isUntaken
    mockQuest.nextPhase = function(_self, p)
        table.insert(rec.calls, 'nextPhase:' .. tostring(p))
    end
    mockQuest.addSection = function(_self, spec)
        mockQuest.sections[#mockQuest.sections + 1] = spec
    end
    mockQuest.addOffer = function(_self, spec)
        mockQuest.offers[#mockQuest.offers + 1] = spec
    end
    mockQuest.event = function(_self, eventName)
        return
        {
            actor = function(_actionSelf, actor)
                return { eventName = eventName, actor = actor }
            end,
        }
    end
    mockQuest.progressEvent = function(_self, eventName, ...)
        return { eventName = eventName, options = { ... }, owned = true }
    end
    mockQuest.noAction = function() return true end

    mockQuest.getProg = function()
        return rec.prog or 0
    end
    mockQuest.getPhase = function() return rec.phase or rec.prog or 0 end
    mockQuest.transition = function(_self, first, second)
        -- A declaration without prog.from is the completion shorthand. The
        -- real builder answers it so the sandbox exercises the production
        -- derivation, and the engine form below records what reaches it.
        if second == nil and first.prog ~= nil and first.prog.from == nil then
            return Quest.transition(mockQuest, first)
        end

        local spec = second or first
        local current = rec.prog or 0
        assert(spec.prog.from == current,
            'transition should read the sandbox Prog store')
        rec.prog = spec.prog.to
        rec.phase = spec.prog.to
        rec.transitionCause = spec.cause
        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
        table.insert(rec.calls, 'nextPhase:' .. tostring(spec.prog.to))
        return 'applied'
    end
    mockQuest.getQuestFlag = function(_self, index)
        return rec.flags and rec.flags[index] == true or false
    end
    mockQuest.setQuestFlag = function(_self, index, value)
        rec.flags = rec.flags or {}
        rec.flags[index] = value == true
    end
    -- The real getFlag/setFlag surface reads and writes named CharVars
    -- on the owned-quest handle, so the stub backs that with its own table.
    mockQuest.getCharVar = function(_self, name)
        return (rec.vars and rec.vars[name]) or 0
    end
    mockQuest.setCharVar = function(_self, name, value)
        rec.vars = rec.vars or {}
        rec.vars[name] = value
    end
    mockQuest.incrementCharVar = function(self, name, delta)
        self:setCharVar(name, (self:getCharVar(name)) + delta)
    end
    -- Named-flag resolution belongs to the real definition surface, so the
    -- stub borrows it rather than re-deriving bits from quest.flags here.
    mockQuest.getFlag = Quest.getFlag
    mockQuest.setFlag = Quest.setFlag
    mockQuest.setFlagAction = Quest.setFlagAction
    mockQuest.saveData = function() end
    mockQuest.clearQuestData = function() end
    mockQuest.updateENpcs = function()
        table.insert(rec.calls, 'updateENpcs')
    end
    mockQuest.newNpcLsMsg = function(_self, sheetRow)
        table.insert(rec.calls, 'newNpcLsMsg:' .. tostring(sheetRow))
    end
    mockQuest.getNpcLsFrom = function()
        return rec.npcLsFrom or 0
    end
end

-- The constructor records the id the file declared: the player form of a flag
-- and every handle operation resolve the owned quest through it.
local function makeQuestStub(mockQuest)
    return
    {
        getByQuestId = function(_id) return mockQuest end,
        new = function(_self, questId, _classPath)
            mockQuest.questId = questId
            -- getFlag/setFlag key the CharVar name on this, same as the real
            -- constructor, so the stub needs it even though it skips
            -- Actor:new for everything else.
            mockQuest.varPrefix = Quest.getVarPrefix(questId)
            return mockQuest
        end,
    }
end

local function installMockPlayer(mockPlayer, rec, mockQuest, mockZone)
    mockPlayer.getID = function() return rec.characterId end
    mockPlayer.getQuest = function(_self, id)
        return freshQuestHandle(rec, mockQuest, id)
    end
    mockPlayer.endEvent = function()
        table.insert(rec.calls, 'endEvent')
    end
    -- The GM instance skip reads this before it compares a quest id; no
    -- sandboxed run stands in for a GM-granted tutorial.
    mockPlayer.getCharVar = function() return 0 end
    mockPlayer.getZone = function() return mockZone end
end

-- Quest fills these in on assignment; the stub cannot, and a
-- framework-supplied delegate would close over the real globals instead of
-- this environment's recorder. The event hook itself is the production one, so
-- a sandboxed opening drives the real GM skip and the real completion; only the
-- shared flow it reaches has to be this environment's copy, which the swap
-- around the call supplies.
local function applyTutorialDefaults(quest, env)
    local tutorial = quest.openingTutorial
    if tutorial == nil then
        return
    end

    tutorial.getQuest = tutorial.getQuest or function(player)
        return player:getQuest(quest.questId)
    end
    tutorial.delegate = tutorial.delegate or function(player, activeQuest, eventName)
        env.callClientFunction(player, 'delegateEvent', player, activeQuest,
            eventName, nil, nil, nil)
    end
    if quest.onEventStarted ~= nil then
        return
    end

    local hook = bahamut.quest.tutorialHook(quest)
    quest.onEventStarted = function(player, actor, triggerName)
        local previous = bahamut.tutorial
        bahamut.tutorial = env.bahamut.tutorial
        hook(player, actor, triggerName)
        bahamut.tutorial = previous
    end
end

local function loadQuestChunk(path, env)
    loadTutorial(env)
    local chunk, err = loadfile(path)
    assert(chunk, 'failed to loadfile ' .. path .. ': ' .. tostring(err))
    setfenv(chunk, env)
    local quest = chunk()
    assert(type(quest) == 'table',
        path .. ' should return a quest table, got ' .. type(quest))
    applyTutorialDefaults(quest, env)
    return quest
end

local function drive(quest, player, actor)
    local co = coroutine.create(quest.onEventStarted)
    local ok, kind = coroutine.resume(co, player, actor, 'noticeEvent')
    while coroutine.status(co) == 'suspended' do
        assert(ok, 'coroutine resume failed: ' .. tostring(kind))
        ok, kind = coroutine.resume(co)
    end

    assert(ok, 'coroutine completed with error: ' .. tostring(kind))
end

local function callsContain(rec, needle)
    for _, call in ipairs(rec.calls) do
        if call == needle then return true end
    end

    return false
end

local function callsMatch(rec, pattern)
    for _, call in ipairs(rec.calls) do
        if call:find(pattern, 1, true) then return true end
    end

    return false
end

local director = {}
do
    local function makeSandbox()
        local rec =
        {
            signals = {},
            waits = {},
            calls = {},
            characterId = claimSandboxCharacterId(),
        }
        local mockQuest = {}
        local mockZone = {}
        local mockWorldMaster = {}
        local mockWorldManager = {}

        local env = makeSandboxEnv(rec)
        env.bahamut.controller = { KEYBOARD = 1, GAMEPAD = 2 }
        env.bahamut.tutorialId =
        {
            CAMERA = 1,
            MOVING = 2,
            TARGETING_FRIENDLY = 3,
            TALKING = 4,
            MAINMENU = 5,
            ACTIVEMODE = 6,
            TARGETING_ENEMY = 7,
            ENGAGECOMBAT = 8,
            BATTLEACTIONS = 9,
            CASTING = 10,
            ACTIONS = 11,
            TP = 12,
            WEAPONSKILLS = 13,
            NPCS = 14,
            NPCLS = 15,
            JOURNAL = 16,
            DEFEATENEMY = 18,
        }
        env.bahamut.modifier =
        {
            MINIMUM_HP_LOCK = 114,
            MINIMUM_TP_LOCK = 116,
        }
        env.Quest = makeQuestStub(mockQuest)

        env.bahamut.widgets = {}
        env.bahamut.widgets.startTutorial = function()
            table.insert(rec.calls, 'startTutorialMode')
        end
        env.bahamut.widgets.endTutorial = function()
            table.insert(rec.calls, 'endTutorialMode')
        end
        env.bahamut.widgets.openTutorial = function(_player, _ctrl, widget)
            table.insert(rec.calls, 'openTutorialWidget:' .. tostring(widget))
        end
        env.bahamut.widgets.closeTutorial = function()
            table.insert(rec.calls, 'closeTutorialWidget')
        end
        env.bahamut.widgets.showTutorialSuccess = function(_player, textId)
            table.insert(rec.calls,
                'showTutorialSuccessWidget:' .. tostring(textId))
        end
        env.attentionMessage = function(_player, textId, idx)
            table.insert(rec.calls,
                'attentionMessage:' .. tostring(textId)
                .. ':' .. tostring(idx))
        end
        env.getWorldMaster = function() return mockWorldMaster end
        env.getWorldManager = function() return mockWorldManager end
        env.getLuaInstance = function()
            return { onSignal = function() end }
        end

        local mockPlayer =
        {
            changeMusic = function(_self, n)
                table.insert(rec.calls, 'changeMusic:' .. tostring(n))
            end,
            changeState = function(_self, n)
                table.insert(rec.calls, 'changeState:' .. tostring(n))
            end,
            sendUserData = function(_self, name)
                table.insert(rec.calls,
                    'sendUserData:' .. tostring(name))
            end,
            sendMessage = function() end,
            disengage = function() table.insert(rec.calls, 'disengage') end,
            setMod = function(_self, mod, val)
                table.insert(rec.calls,
                    'setMod:' .. tostring(mod) .. ':' .. tostring(val))
            end,
            isDiscipleOfWar = function() return false end,
            isDiscipleOfMagic = function() return false end,
            isDiscipleOfHand = function() return false end,
            isDiscipleOfLand = function() return false end,
        }
        installMockPlayer(mockPlayer, rec, mockQuest, mockZone)

        local mockDirector =
        {
            startContentGroup = function()
                table.insert(rec.calls, 'director:startContentGroup')
            end,
        }

        installMockQuest(mockQuest, rec)
        bahamut.test.questScene.install(mockQuest, env)

        mockZone.contentFinished = function()
            table.insert(rec.calls, 'contentFinished')
        end

        mockWorldManager.changeZone = function(_self, _player, area, _privateAreaType, _spawnType, _x, _y, _z, _rotation, zoneId)
            table.insert(rec.calls,
                'changeZone:' .. tostring(zoneId)
                .. ':' .. tostring(area))
        end

        mockWorldManager.engageContentBattleNpc = function(battleNpcId, targetBattleNpcId)
            table.insert(rec.calls,
                'engageContentBattleNpc:' .. tostring(battleNpcId)
                .. ':' .. tostring(targetBattleNpcId))
        end

        return env, rec, mockPlayer, mockDirector
    end

    local function loadDirector(path, env)
        local quest = loadQuestChunk(path, env)
        assert(type(quest.onEventStarted) == 'function',
            'director should set quest.onEventStarted to a function, got '
            .. type(quest.onEventStarted))
        return quest
    end

    local function assertSignalSequence(rec, expected, label)
        assert(#rec.signals == #expected,
            label .. ' should yield ' .. #expected
            .. ' signals, got ' .. #rec.signals
            .. ' (' .. table.concat(rec.signals, ',') .. ')')
        for i, name in ipairs(expected) do
            assert(rec.signals[i] == name,
                label .. ' signal #' .. i .. ' should be ' .. name
                .. ', got ' .. tostring(rec.signals[i]))
        end
    end

    director.makeSandbox = makeSandbox
    director.loadDirector = loadDirector
    director.drive = drive
    director.assertSignalSequence = assertSignalSequence
    director.callsContain = callsContain
    director.callsMatch = callsMatch
end

bahamut.test.msq.director = director

local entity = {}
do
    local function makeSandbox()
        local rec =
        {
            signals = {},
            waits = {},
            calls = {},
            characterId = claimSandboxCharacterId(),
        }
        local mockQuest = {}
        local mockZone = {}
        local mockWorldManager = {}
        local mockWorldMaster = {}

        local env = makeSandboxEnv(rec)
        env.bahamut.messageType = { NPC_LINKSHELL = 39 }
        env.Quest = makeQuestStub(mockQuest)

        env.getWorldManager = function() return mockWorldManager end
        env.getWorldMaster = function() return mockWorldMaster end

        local mockPlayer =
        {
            sendGameMessage = function(_self, _owner, textId)
                table.insert(rec.calls, 'sendGameMessage:' .. tostring(textId))
            end,
            sendGameMessageLocalizedDisplayName = function(_self, _owner, textId)
                table.insert(rec.calls,
                    'sendGameMessageLocalizedDisplayName:' .. tostring(textId))
            end,
        }
        installMockPlayer(mockPlayer, rec, mockQuest, mockZone)

        local mockActor = {}

        installMockQuest(mockQuest, rec)
        bahamut.test.questScene.install(mockQuest, env)

        mockQuest.getCounter = function(_self, i)
            return (rec.counters and rec.counters[i]) or 0
        end
        mockQuest.setCounter = function(_self, i, v)
            table.insert(rec.calls, 'setCounter:' .. tostring(i) .. ':' .. tostring(v))
        end
        mockQuest.readNpcLsMsg = function(_self)
            table.insert(rec.calls, 'readNpcLsMsg')
        end
        mockQuest.endOfNpcLsMsgs = function(_self)
            table.insert(rec.calls, 'endOfNpcLsMsgs')
        end

        mockZone.contentFinished = function() table.insert(rec.calls, 'contentFinished') end

        mockWorldManager.changeZone = function(_self, _player, area, _privateAreaType, _spawnType, _x, _y, _z, _rotation, zoneId)
            table.insert(rec.calls,
                'changeZone:' .. tostring(zoneId) .. ':' .. tostring(area))
        end

        return env, rec, mockPlayer, mockActor
    end

    -- A quest file that declares only sections has no action to drive; the
    -- entity form is the same load with the action callback required.
    local function loadQuest(path, env)
        return loadQuestChunk(path, env)
    end

    local function loadEntity(path, env)
        local quest = loadQuestChunk(path, env)
        assert(type(quest.onEventStarted) == 'function',
            path .. ' should set quest.onEventStarted, got '
            .. type(quest.onEventStarted))
        return quest
    end

    entity.makeSandbox = makeSandbox
    entity.loadQuest = loadQuest
    entity.loadEntity = loadEntity
    entity.drive = drive
    entity.callsContain = callsContain
    entity.callsMatch = callsMatch
end

bahamut.test.msq.entity = entity

local handoff = {}
do
    local function makeEnv(rec)
        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print', 'assert',
                'setmetatable', 'getmetatable', 'unpack',
            }) do
            env[name] = _G[name]
        end

        -- Record grants because the harness has no questReward global.
        env.bahamut = setmetatable(
            {
                questReward =
                {
                    grant = function(_player, rewards)
                        rec.rewards = rewards
                        table.insert(rec.calls, 'questReward.grant')
                    end,
                },
            }, { __index = bahamut })

        env.getStaticActor = function(actorName) return { _actor = actorName } end
        env.getWorldManager = function()
            return
            {
                changeZone = function(_self, _player, area, _privateAreaType, _spawnType, _x, _y, _z, _rotation, zoneId)
                    table.insert(rec.calls,
                        'changeZone:' .. tostring(zoneId) .. ':' .. tostring(area))
                end,
            }
        end
        env.callClientFunction = function(_player, fname, _p, _quest, eventFn)
            if fname == 'delegateEvent' and eventFn then
                table.insert(rec.calls, 'delegateEvent:' .. tostring(eventFn))
            end

            return 1
        end
        return env
    end

    local function makePlayer(rec)
        return
        {
            addQuest = function(_self, questId)
                rec.addQuest = questId
                table.insert(rec.calls, 'addQuest')
            end,
            sendGameMessage = function() end,
            getQuest = function(_self, id)
                return
                {
                    _id = id,
                    getPhase = function() return rec.questPhase or 0 end,
                }
            end,
            completeQuest = function(_self, quest)
                rec.completeQuest = quest
                table.insert(rec.calls, 'completeQuest')
            end,
            addExp = function() end,
            endEvent = function() table.insert(rec.calls, 'endEvent') end,
        }
    end

    local function makeNpc(rec)
        return
        {
            setQuestGraphic = function(_self, _player, value)
                rec.questGraphic = value
                table.insert(rec.calls, 'setQuestGraphic')
            end,
        }
    end

    local function driveHandoff(path, rec, triggerName)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
        local env = makeEnv(rec)
        setfenv(chunk, env)
        local handoffEntity = chunk()
        assert(type(handoffEntity) == 'table'
            and type(handoffEntity.onEventStarted) == 'function',
            path .. ' should return a module table with onEventStarted')
        handoffEntity.onEventStarted(makePlayer(rec), makeNpc(rec), triggerName)
    end

    local function hasCall(rec, needle)
        for _, c in ipairs(rec.calls) do
            if c == needle then return true end
        end

        return false
    end

    -- `from` skips the first `from` calls, so a repeated call can be found in order.
    local function callIndex(rec, needle, from)
        for i = (from or 0) + 1, #rec.calls do
            if rec.calls[i] == needle then return i end
        end

        return nil
    end

    handoff.driveHandoff = driveHandoff
    handoff.hasCall = hasCall
    handoff.callIndex = callIndex
end

bahamut.test.msq.handoff = handoff
