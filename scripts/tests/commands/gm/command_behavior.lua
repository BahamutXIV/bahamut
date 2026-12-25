-----------------------------------
-- Spec: GM Command Behavior
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/spawn.lua')
dofile('scripts/enum/actor_id.lua')

local function newSandboxEnv()
    local env = {}
    for _, name in ipairs(
        {
            'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
            'select', 'string', 'table', 'math', 'print', 'assert', 'error',
            'setmetatable', 'getmetatable', 'rawget', 'rawset', 'unpack',
        }) do
        env[name] = _G[name]
    end

    -- Catalog chunks read enum tables at load; expose them through a fresh
    -- bahamut table so their own writes stay scoped to this sandbox.
    env.bahamut                          =
    {
        quest = bahamut.quest,
        zone = bahamut.zone,
        spawn = bahamut.spawn,
        actorId = bahamut.actorId,
        item = bahamut.item,
        messageType = bahamut.messageType,
        gameMessage = bahamut.gameMessage,
        battleNpcSpawn = bahamut.battleNpcSpawn,
    }
    -- Commands reach quest definitions through the shared Quest class.
    env.Quest                            = Quest
    env._G                               = env
    local gmCommandsChunk, gmCommandsErr = loadfile('scripts/globals/gm_commands.lua')
    assert(gmCommandsChunk, 'failed to load gm commands: ' .. tostring(gmCommandsErr))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    local autoTranslateChunk, autoTranslateErr = loadfile('scripts/utils/autotranslate_places.lua')
    assert(autoTranslateChunk, 'failed to load auto-translate utils: ' .. tostring(autoTranslateErr))
    setfenv(autoTranslateChunk, env)
    autoTranslateChunk()
    return env
end

local zoneUsage = 'Usage: !zone <zone id or name> [x y z] | to:<shortcut> | locations'

local function loadCommand(path)
    local env = newSandboxEnv()
    local utilsChunk, utilsErr = loadfile('scripts/utils/utils.lua')
    assert(utilsChunk, 'failed to load utils: ' .. tostring(utilsErr))
    setfenv(utilsChunk, env)
    utilsChunk()
    local chunk, err = loadfile(path)
    assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
    setfenv(chunk, env)
    return chunk(), env
end

describe('GM pos command', function()
    local function makeMessages()
        local messages = {}
        return messages, function(_self, messageType, sender, message)
            table.insert(messages, { messageType, sender, message })
        end
    end

    it('pos parses coordinates and moves the caller within the current zone', function()
        local command, env = loadCommand('scripts/commands/gm/pos.lua')
        local messages, sendMessage = makeMessages()
        local player =
        {
            actorId = 0x100,
            getPos = function() return { [0] = 1, [1] = 2, [2] = 3, [3] = 1.25, [4] = 23001 } end,
            getPrivateArea = function() return nil end,
            isReadyForPositionChange = function() return true end,
            sendMessage = sendMessage,
        }
        local moves = {}
        local worldManager =
        {
            getArea = function() return {} end,
            movePlayerInZone = function(_self, ...)
                table.insert(moves, { ... })
            end,
        }
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, '10.5 20.25 -30.75')

        assert(#messages == 0, 'self pos move should not echo')
        assert(#moves == 1, 'pos should move exactly once')
        assert(moves[1][1] == player, 'pos should move the caller')
        assert(moves[1][2] == 10.5 and moves[1][3] == 20.25 and moves[1][4] == -30.75,
            'pos should preserve parsed coordinates')
        assert(moves[1][5] == 0 and moves[1][6] == 0, 'pos should reset facing and use spawn type zero')
    end)

    it('pos changes zone for a ready target', function()
        local command, env = loadCommand('scripts/commands/gm/pos.lua')
        local player =
        {
            actorId = 0x100,
            getPos = function() return { [4] = 166 } end,
            isReadyForPositionChange = function() return true end,
        }
        local zoneChanges = {}
        env.getWorldManager = function()
            return
            {
                getArea = function() return {} end,
                changeZone = function(_self, ...)
                    table.insert(zoneChanges, { ... })
                end,
            }
        end

        command.onTrigger(player, '487.445 18.531 672.244 190')

        assert(#zoneChanges == 1, 'ready target should change zone exactly once')
        local change = zoneChanges[1]
        assert(change[1] == player and change[3] == 0 and change[4] == 0x02,
            'pos should change the target zone with the normal spawn type')
        assert(change[5] == 487.445 and change[6] == 18.531 and change[7] == 672.244,
            'pos should preserve cross-zone coordinates')
        assert(change[8] == 0 and change[9] == 190, 'pos should reset facing and use the requested zone')
    end)

    for _, zoneId in ipairs({ 23001, 23002 }) do
        it('pos refuses a not-ready target in zone ' .. zoneId, function()
            local command, env = loadCommand('scripts/commands/gm/pos.lua')
            local messages, sendMessage = makeMessages()
            local caller = { actorId = 0x100, sendMessage = sendMessage }
            local target =
            {
                actorId = 0x101,
                actorName = 'Target',
                getPos = function() return { [4] = 23001 } end,
                isReadyForPositionChange = function() return false end,
            }
            local moves = {}
            local zoneChanges = {}
            env.getWorldManager = function()
                return
                {
                    getPCInWorld = function() return target end,
                    getArea = function() return {} end,
                    movePlayerInZone = function(_self, ...)
                        table.insert(moves, { ... })
                    end,
                    changeZone = function(_self, ...)
                        table.insert(zoneChanges, { ... })
                    end,
                }
            end

            command.onTrigger(caller, '10 20 30 ' .. zoneId .. ' Target')

            assert(#moves == 0, 'not-ready target must not move within the zone')
            assert(#zoneChanges == 0, 'not-ready target must not change zone')
            assert(#messages == 1, 'caller should receive one readiness refusal')
            assert(messages[1][1] == bahamut.messageType.SYSTEM_ERROR, 'refusal should be SYSTEM_ERROR')
            assert(messages[1][2] == '[pos] ', 'refusal should name the pos command')
            assert(messages[1][3] == 'The target is not ready to move. Retry shortly.',
                'refusal should explain target readiness')
        end)
    end

    it('pos rejects non-finite coordinates before dispatch', function()
        local cases =
        {
            { input = '1e309',  value = math.huge },
            { input = '-1e309', value = -math.huge },
            { input = 'nan',    value = 0 / 0 },
        }

        for _, case in ipairs(cases) do
            local pos, posEnv = loadCommand('scripts/commands/gm/pos.lua')
            local posMessages, posSendMessage = makeMessages()
            local posMoves = {}
            local nativeTonumber = tonumber
            posEnv.tonumber = function(value)
                return value == 'nan' and case.value or nativeTonumber(value)
            end
            posEnv.getWorldManager = function()
                return
                {
                    getArea = function() return {} end,
                    movePlayerInZone = function(_self, ...)
                        table.insert(posMoves, { ... })
                    end,
                }
            end
            pos.onTrigger({ sendMessage = posSendMessage }, case.input .. ' 0 0')
            assert(#posMoves == 0, 'pos must not dispatch a non-finite coordinate')
            assert(posMessages[1][3] == 'Coordinates x, y, and z must be finite numbers.',
                'pos should report a specific non-finite coordinate error')
        end
    end)

    local function makePlayer(privateArea)
        local calls = {}
        local player =
        {
            getPos = function()
                return { [0] = 111.5, [1] = 22.25, [2] = -33.75, [3] = 1.5, [4] = 23001 }
            end,
            getPrivateArea = function()
                return privateArea
            end,
            sendMessage = function(_self, msgType, sender, message)
                table.insert(calls, { msgType, sender, message })
            end,
        }
        return player, calls
    end

    it('echoes the formatted position via SYSTEM from "[pos] "', function()
        local command = loadCommand('scripts/commands/gm/pos.lua')
        local player, calls = makePlayer(nil)

        command.onTrigger(player)

        assert(#calls == 1, 'pos should send exactly one message')
        assert(calls[1][1] == 32, 'pos should use SYSTEM (32), got ' .. tostring(calls[1][1]))
        assert(calls[1][2] == '[pos] ', 'pos sender should be "[pos] "')
        assert(calls[1][3] == 'X:111.500 Y:22.250 Z:-33.750 (Rotation: 1.500) Zone:23001',
            'pos message mismatch, got ' .. calls[1][3])
    end)

    it('omits the PA suffix when no private area is active', function()
        local command = loadCommand('scripts/commands/gm/pos.lua')
        local player, calls = makePlayer(nil)

        command.onTrigger(player)

        assert(calls[1][3]:find('PA:', 1, true) == nil, 'pos should not append PA: without an active private area')
    end)

    it('appends the private area suffix when a private area is active', function()
        local command = loadCommand('scripts/commands/gm/pos.lua')
        local player, calls = makePlayer({ name = 'PrivateAreaMasterPast', type = 3 })

        command.onTrigger(player)

        assert(calls[1][3] == 'X:111.500 Y:22.250 Z:-33.750 (Rotation: 1.500) Zone:23001 PA:PrivateAreaMasterPast/3',
            'pos private-area message mismatch, got ' .. calls[1][3])
    end)
end)

describe('GM instance command', function()
    local function loadInstanceCommand()
        local env = newSandboxEnv()
        local catalogChunk, catalogError = loadfile('scripts/data/instance_routes.lua')
        assert(catalogChunk, 'failed to load instance outcome catalog: ' .. tostring(catalogError))
        setfenv(catalogChunk, env)
        catalogChunk()

        local commandChunk, commandError = loadfile('scripts/commands/gm/instance.lua')
        assert(commandChunk, 'failed to load instance command: ' .. tostring(commandError))
        setfenv(commandChunk, env)
        return commandChunk(), env
    end

    local function makePlayer(options)
        options = options or {}
        local messages = {}
        local player =
        {
            getContentGroupId = function() return options.contentGroupId or 0 end,
            getPrivateArea = function() return options.privateArea end,
            getZone = function() return options.zone end,
            getQuest = options.getQuest or function() return nil end,
            getCharVar = options.getCharVar or function() return 0 end,
            addQuest = options.addQuest or function() end,
            abandonQuest = options.abandonQuest or function() end,
            setCharVar = options.setCharVar or function() end,
            kickEvent = options.kickEvent or function() end,
            setLoginDirector = options.setLoginDirector or function() end,
            changeState = options.changeState or function() end,
            sendMessage = function(_self, messageType, sender, message)
                table.insert(messages, { messageType, sender, message })
            end,
        }
        return player, messages
    end

    it('catalogs the three starter tutorial entry contexts', function()
        local _, env = loadInstanceCommand()
        local expected =
        {
            ['tutorial-gridania'] = { 110005, 166, 'SimpleContent30010' },
            ['tutorial-limsa'] = { 110001, 193, 'SimpleContent30002' },
            ['tutorial-uldah'] = { 110009, 184, 'SimpleContent30079' },
        }
        for name, values in pairs(expected) do
            local entry = env.bahamut.instance.entries[name]
            assert(entry ~= nil, 'instance catalog should contain ' .. name)
            assert(entry.questId == values[1], name .. ' quest id mismatch')
            assert(entry.zoneId == values[2], name .. ' zone id mismatch')
            assert(entry.contentName == values[3], name .. ' content name mismatch')
            assert(entry.questPhase == 5, name .. ' should enter at quest phase 5')
        end
    end)

    it('warps to a named private area in the current zone', function()
        local command, env = loadInstanceCommand()
        local player, messages = makePlayer()
        local warps = {}
        env.getWorldManager = function()
            return
            {
                warpToPrivateArea = function(_self, ...)
                    table.insert(warps, { ... })
                end,
            }
        end

        command.onTrigger(player, 'PrivateAreaMasterPast', 1)

        assert(#messages == 0, 'instance should not echo on success')
        assert(#warps == 1, 'instance should request exactly one private-area warp')
        assert(warps[1][1] == player, 'instance should warp the caller')
        assert(warps[1][2] == 'PrivateAreaMasterPast', 'instance should preserve the private-area name')
        assert(warps[1][3] == 1, 'instance should preserve the private-area type')
        assert(warps[1][4] == nil, 'instance should preserve the current position')
    end)

    it('starts an allowlisted tutorial with its quest, director, and content area', function()
        local command, env = loadInstanceCommand()
        local calls = {}
        local temporaryQuest
        local director =
        {
            startDirector = function(_self, isLogin)
                table.insert(calls, { 'startDirector', isLogin })
            end,
        }
        local contentArea =
        {
            getContentDirector = function() return director end,
        }
        local zone =
        {
            createContentArea = function(_self, ...)
                table.insert(calls, { 'createContentArea', ... })
                return contentArea
            end,
        }
        local questActor = { actorId = 0xA0F00000 + 110005 }
        env.getStaticActorById = function(actorId)
            assert(actorId == questActor.actorId,
                'tutorial entry should resolve the Gridania starter quest actor')
            return questActor
        end
        env.getWorldManager = function()
            return
            {
                changeZoneContent = function(_self, ...)
                    table.insert(calls, { 'changeZoneContent', ... })
                end,
            }
        end

        local player, messages = makePlayer(
            {
                zone = zone,
                getQuest = function(_self, questId)
                    assert(questId == 110005, 'tutorial entry should use the catalog quest id')
                    return temporaryQuest
                end,
                addQuest = function(_self, questId, silent)
                    assert(questId == 110005 and silent == true,
                        'tutorial entry should silently seed the catalog quest')
                    temporaryQuest = {}
                end,
                setCharVar = function(_self, name, value)
                    table.insert(calls, { 'setCharVar', name, value })
                end,
                kickEvent = function(_self, ...)
                    table.insert(calls, { 'kickEvent', ... })
                end,
                setLoginDirector = function(_self, ...)
                    table.insert(calls, { 'setLoginDirector', ... })
                end,
                changeState = function(_self, ...)
                    table.insert(calls, { 'changeState', ... })
                end,
            })

        -- Registry order across spec modules is not guaranteed, so the
        -- definition lookup is stubbed rather than read from the collector.
        env.Quest =
        {
            getByQuestId = function(questId)
                assert(questId == 110005,
                    'tutorial entry should look up the catalog quest definition')
                return
                {
                    transition = function(_self, _player, spec)
                        table.insert(calls,
                            { 'transition', spec.milestone, spec.prog.to, spec.journal.phase })
                        return 'applied'
                    end,
                }
            end,
        }

        command.onTrigger(player, 'tutorial-gridania', nil)

        assert(#messages == 0, 'valid tutorial entry should not echo an error')
        assert(calls[1][1] == 'transition' and calls[1][2] == 'gm:instance'
            and calls[1][3] == 5 and calls[1][4] == 5,
            'tutorial entry should seed both trackers at phase 5 through one transition')
        assert(calls[2][1] == 'setCharVar'
            and calls[2][2] == 'gm_instance_tutorial_quest'
            and calls[2][3] == 110005,
            'tutorial entry should mark the temporary quest for cleanup')
        assert(calls[3][1] == 'createContentArea'
            and calls[3][4] == 'man0g01'
            and calls[3][5] == 'SimpleContent30010'
            and calls[3][6] == 'Quest/QuestDirectorMan0g001'
            and calls[3][7] == 166,
            'tutorial entry should create the cataloged Gridania content in zone 166')
        assert(calls[#calls][1] == 'changeZoneContent'
            and calls[#calls][3] == contentArea
            and calls[#calls][4] == 362.409
            and calls[#calls][5] == 4.000
            and calls[#calls][6] == -703.817
            and calls[#calls][7] == 1.542
            and calls[#calls][8] == 16,
            'tutorial entry should use the evidenced Gridania entry transform')
    end)

    it('cleans up an interrupted temporary tutorial quest', function()
        local command, env = loadInstanceCommand()
        local questActor = { actorId = 0xA0F00000 + 110005 }
        local abandoned
        local cleared
        env.getStaticActorById = function(actorId)
            assert(actorId == questActor.actorId,
                'tutorial cleanup should resolve the marked quest actor')
            return questActor
        end
        local player, messages = makePlayer(
            {
                getCharVar = function() return 110005 end,
                getQuest = function(_self, questId)
                    assert(questId == 110005, 'tutorial cleanup should inspect the marked quest')
                    return {}
                end,
                abandonQuest = function(_self, actor)
                    abandoned = actor
                end,
                setCharVar = function(_self, name, value)
                    cleared = { name, value }
                end,
            })

        command.onTrigger(player, 'cleanup', nil)

        assert(abandoned == questActor,
            'tutorial cleanup should abandon the temporary active quest')
        assert(cleared[1] == 'gm_instance_tutorial_quest' and cleared[2] == 0,
            'tutorial cleanup should clear its replay marker')
        assert(#messages == 1 and messages[1][1] == 32,
            'tutorial cleanup should echo one success message')
    end)

    it('routes allowlisted wins and failures through their real content paths', function()
        local command, env = loadInstanceCommand()
        local signals = {}
        local failures = 0
        env.sendSignal = function(signal)
            table.insert(signals, signal)
        end

        local tutorial, tutorialMessages = makePlayer(
            {
                privateArea = { name = 'SimpleContent30010', type = 1 },
            })
        command.onTrigger(tutorial, 'win', nil)

        local escort, escortMessages = makePlayer(
            {
                privateArea = { name = 'SimpleContentMan0g101', type = 1 },
                zone =
                {
                    contentFailed = function()
                        failures = failures + 1
                    end,
                },
            })
        command.onTrigger(escort, 'fail', nil)

        assert(#tutorialMessages == 0 and #escortMessages == 0,
            'supported instance outcomes should not echo errors')
        assert(#signals == 1 and signals[1] == 'battleComplete',
            'tutorial win should send only the real completion signal')
        assert(failures == 1,
            'escort failure should invoke the content abort path exactly once')
    end)

    it('unblocks a tutorial when its battle roster is already dead', function()
        local _, env = loadInstanceCommand()
        local signals = {}
        env.sendSignal = function(signal)
            table.insert(signals, signal)
        end
        env.getWorldManager = function()
            return { spawnBattleNpcById = function() return { actorId = 1 } end }
        end
        env.bahamut.modifier = { MINIMUM_HP_LOCK = 114 }
        -- onUpdate hands the roster to the shared skirmish driver; this spec
        -- covers only the completion signal.
        env.bahamut.ally = { updateSkirmish = function() end, applyStoryStats = function() end }
        env.bahamut.bnpcClass = { YDA = 0 }

        local player =
        {
            actorId = 0x100,
            isEngaged = function() return false end,
            currentParty = { addMember = function() end },
            setMod = function() end,
        }
        local yielded = false
        local area =
        {
            runId = 1,
            spawnActor = function() return nil end,
            getMobs = function() return {} end,
            getAllies = function() return {} end,
            getPlayers = function()
                yielded = false
                return function()
                    if yielded then return nil end

                    yielded = true
                    return player
                end
            end,
        }

        local chunk, loadError = loadfile(
            'scripts/instances/quests/Central_Shroud/Sundered_Skies.lua')
        assert(chunk, 'failed to load Gridania tutorial content: ' .. tostring(loadError))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()

        content.onCreate(player, area, { addMember = function() end })
        content.onUpdate(player, area)
        content.onUpdate(player, area)

        assert(#signals == 1 and signals[1] == 'battleComplete',
            'dead tutorial roster should emit only battleComplete and only once')
    end)

    it('rejects unsupported or context-free content outcomes', function()
        local command, env = loadInstanceCommand()
        local signals = {}
        env.sendSignal = function(signal)
            table.insert(signals, signal)
        end

        local outside = makePlayer()
        command.onTrigger(outside, 'win', nil)

        local unknown = makePlayer(
            {
                privateArea = { name = 'UnknownContent', type = 1 },
            })
        command.onTrigger(unknown, 'win', nil)

        local tutorial = makePlayer(
            {
                privateArea = { name = 'SimpleContent30010', type = 1 },
            })
        command.onTrigger(tutorial, 'fail', nil)

        assert(#signals == 0, 'unsupported instance outcomes must not send a signal')
    end)

    it('rejects missing, malformed, out-of-range, and duty requests', function()
        local command, env = loadInstanceCommand()
        local warps = {}
        env.getWorldManager = function()
            return
            {
                warpToPrivateArea = function(_self, ...)
                    table.insert(warps, { ... })
                end,
            }
        end

        local missing = makePlayer()
        command.onTrigger(missing, nil, nil)

        local maxName = string.rep('A', 32)
        local maxLength = makePlayer()
        command.onTrigger(maxLength, maxName, 1)

        local tooLong = makePlayer()
        command.onTrigger(tooLong, string.rep('A', 33), 1)

        local malformed = makePlayer()
        command.onTrigger(malformed, '../PrivateArea', 1)

        local outOfRange = makePlayer()
        command.onTrigger(outOfRange, 'PrivateAreaMasterPast', 256)

        local inDuty = makePlayer({ contentGroupId = 1 })
        command.onTrigger(inDuty, 'PrivateAreaMasterPast', 1)

        local activeQuest = makePlayer(
            {
                getQuest = function() return {} end,
            })
        command.onTrigger(activeQuest, 'tutorial-gridania', nil)

        assert(#warps == 1 and warps[1][2] == maxName and warps[1][3] == 1,
            'instance should accept only names within the 32-byte storage contract')
    end)
end)

describe('GM zone command', function()
    local function loadZoneCommand()
        return loadCommand('scripts/commands/gm/zone.lua')
    end

    local function makePlayer(currentZoneId, contentGroupId)
        local calls = {}
        local player =
        {
            getPos = function()
                return { [0] = 5.0, [1] = 6.0, [2] = 7.0, [3] = 1.25, [4] = currentZoneId }
            end,
            getContentGroupId = function() return contentGroupId or 0 end,
            isReadyForPositionChange = function() return true end,
            sendMessage = function(_self, msgType, sender, message)
                table.insert(calls, { msgType, sender, message })
            end,
        }
        return player, calls
    end

    local function makeWorldManager(knownZones, nameToId, entranceDefaults)
        local calls = { changeZone = {}, movePlayerInZone = {} }
        local worldManager =
        {
            changeZone = function(_self, ...)
                table.insert(calls.changeZone, { ... })
            end,
            movePlayerInZone = function(_self, ...)
                table.insert(calls.movePlayerInZone, { ... })
            end,
            getArea = function(_self, zoneId)
                if knownZones[zoneId] then
                    return {}
                end

                return nil
            end,
            getZoneIdByName = function(_self, name)
                local found = (nameToId or {})[string.lower(name)]
                if type(found) == 'table' then
                    return nil, found
                end

                return found or 0
            end,
            getZoneEntranceId = function(_self, zoneId)
                return (entranceDefaults or {})[zoneId] or 0
            end,
        }
        return worldManager, calls
    end

    it('echoes usage and calls nothing when the zone argument is nil', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, nil)

        assert(#wmCalls.changeZone == 0, 'zone should not call changeZone without a zone argument')
        assert(#wmCalls.movePlayerInZone == 0, 'zone should not call movePlayerInZone without a zone argument')
        assert(#calls == 2, 'zone should send the reason and the usage line')
        assert(calls[1][1] == 33, 'zone usage echo should use SYSTEM_ERROR (33)')
        assert(calls[1][2] == '[zone] ', 'zone sender should be "[zone] "')
        assert(calls[1][3] == 'A zone id or name is required.', 'zone reason text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == zoneUsage, 'zone usage text mismatch, got ' .. calls[2][3])
    end)

    it('echoes usage and calls nothing when only some coordinates are given', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, '23001 10')

        assert(#wmCalls.changeZone == 0, 'zone partial coords should not call changeZone')
        assert(#wmCalls.movePlayerInZone == 0, 'zone partial coords should not call movePlayerInZone')
        assert(#calls == 2, 'zone partial coords should send the reason and the usage line')
        assert(calls[1][3] == 'Coordinates must be three finite numbers: x y z.',
            'zone partial coords reason text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == zoneUsage, 'zone partial coords usage text mismatch, got ' .. calls[2][3])
    end)

    it('moves within the current zone when the numeric id matches and coords are given', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, '23001 10 20 30')

        assert(#calls == 0, 'zone same-zone move should not echo a message')
        assert(#wmCalls.changeZone == 0, 'zone same-zone move should not call changeZone')
        assert(#wmCalls.movePlayerInZone == 1, 'zone same-zone move should call movePlayerInZone once')
        local args = wmCalls.movePlayerInZone[1]
        assert(args[1] == player, 'movePlayerInZone should target the player')
        assert(args[2] == 10 and args[3] == 20 and args[4] == 30, 'movePlayerInZone should use the requested coordinates')
        assert(args[5] == 1.25, 'movePlayerInZone should preserve the current facing')
        assert(args[6] == 0x00, 'movePlayerInZone should use spawn type 0')
    end)

    it('changes zone by numeric id with explicit coordinates', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true, [24002] = true })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, '24002 10 20 30')

        assert(#calls == 0, 'zone cross-zone change should not echo a message')
        assert(#wmCalls.movePlayerInZone == 0, 'zone cross-zone change should not call movePlayerInZone')
        assert(#wmCalls.changeZone == 1, 'zone cross-zone change should call changeZone once')
        local args = wmCalls.changeZone[1]
        assert(args[1] == player, 'changeZone should target the player')
        assert(args[9] == 24002, 'changeZone should target the requested zone')
        assert(args[2] == nil, 'changeZone should leave the private area unset')
        assert(args[3] == 0, 'changeZone should use private area type 0')
        assert(args[4] == 0x02, 'changeZone should use spawn type 0x02')
        assert(args[5] == 10 and args[6] == 20 and args[7] == 30, 'changeZone should use the requested coordinates')
        assert(args[8] == 0.00, 'changeZone should use rotation 0.00')
    end)

    it('resolves a zone name case-insensitively and changes zone with explicit coordinates', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager(
            { [23001] = true, [131] = true },
            { ['sea0dungeon01'] = 131 })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Sea0Dungeon01 10 20 30')

        assert(#calls == 0, 'zone name change should not echo a message')
        assert(#wmCalls.changeZone == 1, 'zone name change should call changeZone once')
        assert(wmCalls.changeZone[1][9] == 131, 'zone name change should resolve to the mapped zone id')
    end)

    it('resolves a spaceless retail display name case-insensitively', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        -- Zone-name matching is case-insensitive and ignores spaces.
        local worldManager, wmCalls = makeWorldManager(
            { [23001] = true, [155] = true },
            { ['gridania'] = 155 })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Gridania 10 20 30')

        assert(#calls == 0, 'zone display-name change should not echo a message')
        assert(#wmCalls.changeZone == 1, 'zone display-name change should call changeZone once')
        assert(wmCalls.changeZone[1][9] == 155, 'zone display-name change should resolve to the mapped zone id')
    end)

    it('still resolves a zone code hit alongside display-name aliases', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager(
            { [23001] = true, [155] = true },
            { ['gridania'] = 155, ['fst0town01'] = 155 })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'fst0Town01 10 20 30')

        assert(#calls == 0, 'zone code change should not echo a message')
        assert(#wmCalls.changeZone == 1, 'zone code change should call changeZone once')
        assert(wmCalls.changeZone[1][9] == 155, 'zone code change should resolve to the mapped zone id')
    end)

    it('lands at the zone default entrance when a name resolves and no coords are given', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager(
            { [23001] = true, [131] = true },
            { ['sea0dungeon01'] = 131 },
            { [131] = 7 })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'sea0dungeon01')

        assert(#calls == 0, 'zone entrance-default change should not echo a message')
        assert(#wmCalls.changeZone == 1, 'zone entrance-default change should call changeZone once')
        local args = wmCalls.changeZone[1]
        assert(args[1] == player, 'entrance changeZone should target the player')
        assert(args[2] == 7 and #args == 2, 'entrance changeZone should call the two-argument entrance form')
    end)

    it('falls back to 0,0,0 when the target zone has no registered entrance', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true, [24002] = true })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, '24002')

        assert(#calls == 0, 'zone cross-zone default should not echo a message')
        assert(#wmCalls.changeZone == 1, 'zone cross-zone default should call changeZone once')
        local args = wmCalls.changeZone[1]
        assert(args[5] == 0 and args[6] == 0 and args[7] == 0, 'changeZone should default missing coordinates to 0,0,0')
    end)

    it('refuses same-zone, cross-zone and entrance moves while the caller is not ready', function()
        for _, args in ipairs({ { '23001 10 20 30' }, { '24002 10 20 30' }, { 'sea0dungeon01' } }) do
            local command, env = loadZoneCommand()
            local player, calls = makePlayer(23001)
            player.isReadyForPositionChange = function() return false end
            local worldManager, wmCalls = makeWorldManager({ [23001] = true, [24002] = true, [24003] = true },
                { sea0dungeon01 = 24003 }, { [24003] = 1100105 })
            env.getWorldManager = function() return worldManager end

            command.onTrigger(player, args[1])

            assert(#wmCalls.changeZone == 0 and #wmCalls.movePlayerInZone == 0,
                'a not-ready caller must not move for !zone ' .. args[1])
            assert(#calls == 1 and calls[1][1] == bahamut.messageType.SYSTEM_ERROR and calls[1][2] == '[zone] ' and
                calls[1][3] == 'You are not ready to move. Retry shortly.',
                'a not-ready caller should receive one readiness refusal for !zone ' .. args[1])
        end
    end)

    it('echoes leave the duty first and does not change zone while in a content group', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001, 42)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true, [24002] = true })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, '24002 10 20 30')

        assert(#wmCalls.changeZone == 0, 'zone should not call changeZone while in a content group')
        assert(#calls == 1, 'zone should send exactly one message')
        assert(calls[1][3] == 'Leave the duty first.', 'zone duty-refusal text mismatch, got ' .. calls[1][3])
    end)

    it('echoes unknown zone and does not change zone for an unregistered numeric id', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, '99999 10 20 30')

        assert(#wmCalls.changeZone == 0, 'zone should not call changeZone for an unknown zone id')
        assert(#calls == 1, 'zone should send exactly one message')
        assert(calls[1][3] == 'Unknown zone 99999.', 'zone unknown-zone text mismatch, got ' .. calls[1][3])
    end)

    it('echoes unknown zone for a name that does not resolve', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'nowhere 10 20 30')

        assert(#wmCalls.changeZone == 0, 'zone should not call changeZone for an unresolved name')
        assert(#calls == 2, 'zone should send the reason and the usage line')
        assert(calls[1][3] == 'Unknown zone "nowhere".', 'zone unknown-name text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == zoneUsage, 'zone unknown-name usage text mismatch, got ' .. calls[2][3])
    end)

    it('takes an unquoted multi-word name and a trailing position', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager(
            { [23001] = true, [150] = true },
            { ['central shroud'] = 150 },
            { [150] = 7 })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Central Shroud 10 20 30')
        command.onTrigger(player, 'Central Shroud', '10 -20.5 30')
        command.onTrigger(player, 'Central Shroud')

        assert(#calls == 0, 'multi-word names should not echo a message')
        assert(#wmCalls.changeZone == 3, 'each form should change zone once')
        for index = 1, 2 do
            local args = wmCalls.changeZone[index]
            assert(args[9] == 150, 'the name should resolve without its position')
            assert(args[6] == (index == 1 and 20 or -20.5), 'the position should be read from the tail')
        end

        assert(wmCalls.changeZone[3][2] == 7 and #wmCalls.changeZone[3] == 2,
            'a name alone should land at the zone entrance')
    end)

    it('refuses an incomplete position tail unless the whole text is a zone name', function()
        for _, text in ipairs({ 'Central Shroud 1 2', 'Central Shroud 1', '23001 1 2', '23001 1' }) do
            local command, env = loadZoneCommand()
            local player, calls = makePlayer(23001)
            local worldManager, wmCalls = makeWorldManager({ [23001] = true, [150] = true },
                { ['central shroud'] = 150 })
            env.getWorldManager = function() return worldManager end

            command.onTrigger(player, text)

            assert(#wmCalls.changeZone == 0 and #wmCalls.movePlayerInZone == 0, 'no move for !zone ' .. text)
            assert(#calls == 2 and calls[1][1] == bahamut.messageType.SYSTEM_ERROR and
                calls[1][3] == 'Coordinates must be three finite numbers: x y z.' and calls[2][3] == zoneUsage,
                'an incomplete tail should be a usage refusal for !zone ' .. text)
        end

        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true, [24002] = true, [150] = true },
            { ['rhotano sea 2'] = 24002, ['central shroud'] = 150 })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Rhotano Sea 2')
        assert(#calls == 0 and #wmCalls.changeZone == 1 and wmCalls.changeZone[1][9] == 24002,
            'a name that ends in a number should win over an incomplete tail')

        command.onTrigger(player, 'Central Shroud', '1 2')
        assert(#calls == 2 and calls[1][3] == 'Coordinates must be three finite numbers: x y z.',
            'a tail after a quoted name must hold three numbers')
    end)

    it('does not read nan or infinity as a position', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true, [150] = true },
            { ['central shroud'] = 150 })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Central Shroud 1 2 nan')
        command.onTrigger(player, 'Central Shroud 1 2 inf')
        command.onTrigger(player, 'Central Shroud 1 2 1e999')
        assert(#wmCalls.changeZone == 0, 'a non-finite tail must not move')
        assert(#calls == 6 and calls[1][3] == 'Unknown zone "Central Shroud 1 2 nan".',
            'a non-finite tail stays in the name, got ' .. calls[1][3])

        command.onTrigger(player, 'Central Shroud', '1 2 inf')
        assert(#wmCalls.changeZone == 0 and calls[7][3] == 'Coordinates must be three finite numbers: x y z.',
            'a non-finite tail after a quoted name is refused')
    end)

    it('names the candidate ids when a typed name is shared by several zones', function()
        local command, env = loadZoneCommand()
        local player, calls = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true, [133] = true, [230] = true },
            { ['limsa lominsa'] = { 133, 230 } })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Limsa Lominsa')
        command.onTrigger(player, 'Limsa Lominsa 1 2 3')

        assert(#wmCalls.changeZone == 0, 'an ambiguous name must not move')
        assert(#calls == 2, 'each ambiguous name should send one message')
        for index = 1, 2 do
            assert(calls[index][1] == bahamut.messageType.SYSTEM_ERROR and calls[index][2] == '[zone] ' and
                calls[index][3] == 'Zone "Limsa Lominsa" matches IDs 133, 230. Use an ID.',
                'ambiguous name text mismatch, got ' .. calls[index][3])
        end
    end)

    it('changes to zone 133 for the Limsa Lominsa place selection', function()
        local command, env          = loadZoneCommand()
        local player, calls         = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true, [133] = true }, nil, { [133] = 7 })
        env.getWorldManager         = function() return worldManager end

        command.onTrigger(player, { category = 20, key = 1051 })

        assert(#calls == 0, 'place selection should not echo a message')
        assert(#wmCalls.changeZone == 1, 'place selection should call changeZone once')
        assert(wmCalls.changeZone[1][2] == 7, 'place selection should land at the zone 133 entrance')
    end)

    it('changes zone for an unshared place key with coordinates', function()
        local command, env          = loadZoneCommand()
        local player, calls         = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true, [131] = true })
        env.getWorldManager         = function() return worldManager end

        command.onTrigger(player, { category = 20, key = 1101 }, '10 20 30')

        assert(#calls == 0, 'place selection with coordinates should not echo a message')
        assert(#wmCalls.changeZone == 1, 'place selection with coordinates should call changeZone once')
        local args = wmCalls.changeZone[1]
        assert(args[9] == 131, 'place 1101 should resolve to zone 131')
        assert(args[5] == 10 and args[6] == 20 and args[7] == 30, 'place selection should keep the coordinates')
    end)

    it('refuses a place key shared by several zones and lists them', function()
        local command, env          = loadZoneCommand()
        local player, calls         = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true, [128] = true, [141] = true })
        env.getWorldManager         = function() return worldManager end

        command.onTrigger(player, { category = 20, key = 1001 })

        assert(#wmCalls.changeZone == 0, 'an ambiguous place should not change zone')
        assert(#calls == 1, 'an ambiguous place should send one message')
        assert(calls[1][1] == 33 and calls[1][2] == '[zone] ', 'ambiguous place refusal should use the error channel')
        assert(calls[1][3] == 'Auto-translate place 1001 matches zones 128, 141. Use !zone <id>.',
            'ambiguous place text mismatch, got ' .. calls[1][3])
    end)

    it('refuses an unknown place key and a selection that is not a place', function()
        local command, env          = loadZoneCommand()
        local player, calls         = makePlayer(23001)
        local worldManager, wmCalls = makeWorldManager({ [23001] = true })
        env.getWorldManager         = function() return worldManager end

        command.onTrigger(player, { category = 20, key = 9999 })
        command.onTrigger(player, { category = 8, key = 974 })

        assert(#wmCalls.changeZone == 0, 'refused selections should not change zone')
        assert(#calls == 3, 'refusals should send the unknown place line, the reason and the usage line')
        assert(calls[1][3] == 'Auto-translate place 9999 has no zone.', 'unknown place text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == 'Auto-translate selection [8,974] is not a place.',
            'non-place text mismatch, got ' .. calls[2][3])
        assert(calls[3][3] == zoneUsage, 'non-place usage text mismatch, got ' .. calls[3][3])
    end)

    it('carries the zone to place-key relation and its anchors', function()
        local _, env        = loadZoneCommand()
        local autoTranslate = env.bahamut.autoTranslate
        local rows          = 0
        for zoneId, placeKey in pairs(autoTranslate.zonePlaceKeys) do
            rows = rows + 1
            assert(zoneId ~= 0 and type(placeKey) == 'number', 'relation rows should map nonzero zones to keys')
        end

        assert(rows == 110, 'relation should carry 110 zone rows, got ' .. rows)
        assert(autoTranslate.PLACE_CATEGORY == 20, 'place selections should use category 20')
        for zoneId, placeKey in pairs({ [133] = 1051, [230] = 1051, [236] = 1041, [269] = 1041, [237] = 1011, [270] = 1011 }) do
            assert(autoTranslate.zonePlaceKeys[zoneId] == placeKey, 'relation anchor mismatch for zone ' .. zoneId)
        end

        local zoneId, reason, candidates = autoTranslate.placeZone({ category = 20, key = 1041 })
        assert(zoneId == nil and reason == 'ambiguous', 'place 1041 should stay ambiguous')
        assert(#candidates == 2 and candidates[1] == 236 and candidates[2] == 269, 'place 1041 should list 236 and 269')
        assert(autoTranslate.placeZone({ category = 20, key = 1051 }) == 133, 'place 1051 should alias to 133')
    end)
end)

describe('GM zone named destinations', function()
    local function loadShortcutCommand()
        local env = newSandboxEnv()
        local teleportDataChunk = assert(loadfile('scripts/data/teleports.lua'))
        setfenv(teleportDataChunk, env)
        teleportDataChunk()
        local teleportsChunk = assert(loadfile('scripts/globals/teleports.lua'))
        setfenv(teleportsChunk, env)
        teleportsChunk()

        local commandChunk = assert(loadfile('scripts/commands/gm/zone.lua'))
        setfenv(commandChunk, env)
        return commandChunk(), env
    end

    local function makePlayer(contentGroupId)
        local calls = {}
        local player =
        {
            sendMessage = function(_self, msgType, sender, message)
                table.insert(calls, { msgType, sender, message })
            end,
            getContentGroupId = function() return contentGroupId or 0 end,
            isReadyForPositionChange = function() return true end,
        }
        return player, calls
    end

    it('echoes usage when called with no name', function()
        local command, env = loadShortcutCommand()
        local player, calls = makePlayer()
        env.getWorldManager = function() error('named destination usage should not call getWorldManager') end

        command.onTrigger(player, nil)

        assert(#calls == 2, 'named destination usage should send the reason and the usage line')
        assert(calls[1][2] == '[zone] ', 'named destination sender should be "[zone] "')
        assert(calls[1][3] == 'A zone id or name is required.',
            'named destination reason text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == zoneUsage, 'named destination usage text mismatch, got ' .. calls[2][3])
    end)

    it('lists every named destination in alphabetical order', function()
        local command, env = loadShortcutCommand()
        local player, calls = makePlayer()
        env.getWorldManager = function() error('named destination locations should not call getWorldManager') end

        command.onTrigger(player, 'locations')

        local names = {}
        for name in pairs(env.bahamut.teleport.id) do
            names[#names + 1] = name
        end

        table.sort(names)
        assert(#calls == #names, 'locations should list every destination once')
        for index, name in ipairs(names) do
            assert(calls[index][1] == 32, 'locations should use SYSTEM (32)')
            assert(calls[index][3] == name, 'locations should use alphabetical primary names')
        end
    end)

    it('echoes unknown location and usage on a lookup miss', function()
        local command, env = loadShortcutCommand()
        local player, calls = makePlayer()
        env.getWorldManager = function() error('named destination miss should not call getWorldManager') end

        command.onTrigger(player, 'to:nowhere')

        assert(#calls == 1, 'shortcut miss should send exactly one message')
        assert(calls[1][3] == 'Unknown location "nowhere". Use !zone locations to list them.', 'named destination miss text mismatch, got ' .. calls[1][3])
    end)

    it('rejects shortcut coordinates without moving the player', function()
        local command, env = loadShortcutCommand()
        local player, calls = makePlayer()
        env.getWorldManager = function() error('ambiguous shortcut must not move') end

        command.onTrigger(player, 'to:choco_limsa 1 2 3')

        assert(#calls == 2 and calls[1][3] == 'to:<shortcut> and locations do not take coordinates.'
            and calls[2][3] == zoneUsage,
            'shortcut plus coordinates should explain the supported forms')
    end)

    it('keeps the three chocobo exits and their facing on zone transitions', function()
        local command, env = loadShortcutCommand()
        local player, calls = makePlayer()
        local moves = {}
        player.getPos = function() error('named destinations must use changeZone even in the current zone') end
        env.getWorldManager = function()
            return { changeZone = function(_self, ...) moves[#moves + 1] = { ... } end }
        end

        local expected =
        {
            { 'choco_limsa',    128, -6.032,  46.356,  132.572,  3.034 },
            { 'choco_gridania', 150, 333.271, 5.889,   -943.275, 0.794 },
            { 'choco_uldah',    170, -26.088, 181.846, -79.438,  2.579 },
        }
        for _, entry in ipairs(expected) do
            command.onTrigger(player, 'to:' .. entry[1])
        end

        assert(#calls == 0 and #moves == 3, 'each chocobo exit should retain a separate destination')
        for index, entry in ipairs(expected) do
            local move = moves[index]
            assert(move[9] == entry[2] and move[4] == 0x02 and move[5] == entry[3] and
                move[6] == entry[4] and move[7] == entry[5] and move[8] == entry[6],
                'chocobo exit must retain its coordinates, facing, and spawn type')
        end
    end)

    it('changes zone to a known teleport shortcut by its primary key', function()
        local command, env = loadShortcutCommand()
        local player, calls = makePlayer()
        local changeZoneCalls = {}
        env.getWorldManager = function()
            return
            {
                changeZone = function(_self, ...)
                    table.insert(changeZoneCalls, { ... })
                end,
            }
        end

        command.onTrigger(player, 'to:choco_limsa')

        assert(#calls == 0, 'named destination shortcut hit should not echo a message')
        assert(#changeZoneCalls == 1, 'named destination shortcut hit should call changeZone once')
        local args = changeZoneCalls[1]
        assert(args[9] == 128, 'named destination chocobo exit should target zone 128')
        assert(args[5] == -6.032 and args[6] == 46.356 and args[7] == 132.572, 'named destination chocobo exit coordinates mismatch')
    end)

    it('refuses a shortcut while the caller is not ready', function()
        local command, env = loadShortcutCommand()
        local player, calls = makePlayer()
        player.isReadyForPositionChange = function() return false end
        env.getWorldManager = function() error('a not-ready caller must not take a shortcut') end

        command.onTrigger(player, 'to:choco_limsa')

        assert(#calls == 1 and calls[1][1] == bahamut.messageType.SYSTEM_ERROR and calls[1][2] == '[zone] ' and
            calls[1][3] == 'You are not ready to move. Retry shortly.',
            'a not-ready shortcut should send one readiness refusal')
    end)

    it('echoes leave the duty first and does not change zone while in a content group', function()
        local command, env = loadShortcutCommand()
        local player, calls = makePlayer(42)
        env.getWorldManager = function() error('named destination should not call getWorldManager while in a content group') end

        command.onTrigger(player, 'to:choco_limsa')

        assert(#calls == 1, 'named destination should send exactly one message while in a content group')
        assert(calls[1][3] == 'Leave the duty first.', 'named destination duty-refusal text mismatch, got ' .. calls[1][3])
    end)

    it('changes zone to a known teleport shortcut case-insensitively', function()
        local command, env = loadShortcutCommand()
        local player, calls = makePlayer()
        local changeZoneCalls = {}
        env.getWorldManager = function()
            return
            {
                changeZone = function(_self, ...)
                    table.insert(changeZoneCalls, { ... })
                end,
            }
        end

        command.onTrigger(player, 'to:ChOcO_LiMsA')

        assert(#calls == 0, 'named destination primary-name hit should not echo a message')
        assert(#changeZoneCalls == 1, 'named destination primary-name hit should call changeZone once')
        assert(changeZoneCalls[1][9] == 128, 'named destination chocobo exit should resolve to its authored zone')
    end)
end)

describe('GM speed command', function()
    it('keeps absolute zero distinct from reset and rejects invalid values', function()
        local command = loadCommand('scripts/commands/gm/speed.lua')
        local calls = {}
        local player =
        {
            setMovementSpeed = function(_self, value) calls[#calls + 1] = { value = value } end,
            sendMessage = function() end,
        }
        for _, value in ipairs({ 0, 1, 5, 255 }) do
            command.onTrigger(player, tostring(value))
            assert(calls[#calls].value == value)
        end

        command.onTrigger(player, 'reset')
        assert(#calls == 5 and calls[5].value == nil)
        for _, value in ipairs({ '-1', '256', 'nan', 'inf', '5x', '' }) do
            command.onTrigger(player, value)
        end

        command.onTrigger(player, nil)
        assert(#calls == 5, 'invalid input must not change or reset speed')
    end)
end)

describe('GM release command', function()
    local function makePlayer()
        local calls = {}
        local player =
        {
            actorId = 0x100,
            sendMessage = function(_self, msgType, sender, message)
                table.insert(calls, { msgType, sender, message })
            end,
        }
        return player, calls
    end

    local function makeWorldManager(playersByName)
        local releaseCalls = {}
        local worldManager =
        {
            releasePlayer = function(_self, target)
                table.insert(releaseCalls, target)
            end,
            getPCInWorld = function(_self, name)
                return (playersByName or {})[name]
            end,
        }
        return worldManager, releaseCalls
    end

    it('releases the caller and echoes confirmation when no name is given', function()
        local command, env = loadCommand('scripts/commands/gm/release.lua')
        local player, calls = makePlayer()
        local worldManager, releaseCalls = makeWorldManager()
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, nil)

        assert(#releaseCalls == 1 and releaseCalls[1] == player,
            'release with no name should release the caller (an actor-like table)')
        assert(#calls == 1, 'release should send exactly one message')
        assert(calls[1][3] == 'Released yourself.', 'release self confirmation text mismatch, got ' .. calls[1][3])
    end)

    it('resolves a named target and releases it', function()
        local command, env = loadCommand('scripts/commands/gm/release.lua')
        local player, calls = makePlayer()
        local resolvedTarget = { actorId = 0x200, actorName = 'Naoki' }
        local worldManager, releaseCalls = makeWorldManager({ Naoki = resolvedTarget })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Naoki')

        assert(#releaseCalls == 1 and releaseCalls[1] == resolvedTarget,
            'release should release the resolved target table')
        assert(calls[1][3] == 'Released Naoki.', 'release named confirmation text mismatch, got ' .. calls[1][3])
    end)

    it('echoes a not-found reason then usage and does not release on a resolution miss', function()
        local command, env = loadCommand('scripts/commands/gm/release.lua')
        local player, calls = makePlayer()
        local worldManager, releaseCalls = makeWorldManager()
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Ghost')

        assert(#releaseCalls == 0, 'release should not call releasePlayer on a resolution miss')
        assert(#calls == 2, 'release miss should send exactly two messages')
        assert(calls[1][3] == 'Player "Ghost" is not connected in this world.', 'release miss reason text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == 'Usage: !release [player]', 'release miss usage text mismatch, got ' .. calls[2][3])
    end)
end)

describe('GM goto command', function()
    local function makePlayer(contentGroupId)
        local calls = {}
        local player =
        {
            actorId = 0x100,
            sendMessage = function(_self, msgType, sender, message)
                table.insert(calls, { msgType, sender, message })
            end,
            getContentGroupId = function() return contentGroupId or 0 end,
            isReadyForPositionChange = function() return true end,
        }
        return player, calls
    end

    local function makeWorldManager(playersByName)
        local warpCalls = {}
        local worldManager =
        {
            warpToActor = function(_self, target)
                table.insert(warpCalls, target)
            end,
            getPCInWorld = function(_self, name)
                return (playersByName or {})[name]
            end,
        }
        return worldManager, warpCalls
    end

    it('echoes usage and never calls warpToActor when name is nil', function()
        local command, env = loadCommand('scripts/commands/gm/goto.lua')
        local player, calls = makePlayer()
        env.getWorldManager = function() error('goto usage should not call getWorldManager') end

        command.onTrigger(player, nil)

        assert(#calls == 2, 'goto usage should send the reason and the usage line')
        assert(calls[1][3] == 'A player name is required.', 'goto reason text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == 'Usage: !goto <player name>', 'goto usage text mismatch, got ' .. calls[2][3])
    end)

    it('resolves a named target and warps the caller to it', function()
        local command, env = loadCommand('scripts/commands/gm/goto.lua')
        local player, calls = makePlayer()
        local resolvedTarget = { actorId = 0x200, actorName = 'Naoki' }
        local worldManager, warpCalls = makeWorldManager({ Naoki = resolvedTarget })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Naoki')

        assert(#calls == 0, 'goto hit should not echo a message')
        assert(#warpCalls == 1 and warpCalls[1] == resolvedTarget,
            'goto should warp the caller to the resolved target table')
    end)

    it('echoes a not-found reason then usage and does not warp on a resolution miss', function()
        local command, env = loadCommand('scripts/commands/gm/goto.lua')
        local player, calls = makePlayer()
        local worldManager, warpCalls = makeWorldManager()
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Ghost')

        assert(#warpCalls == 0, 'goto should not call warpToActor on a resolution miss')
        assert(#calls == 2, 'goto miss should send exactly two messages')
        assert(calls[1][3] == 'Player "Ghost" is not connected in this world.', 'goto miss reason text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == 'Usage: !goto <player name>', 'goto miss usage text mismatch, got ' .. calls[2][3])
    end)

    it('refuses to warp while the caller is not ready', function()
        local command, env = loadCommand('scripts/commands/gm/goto.lua')
        local player, calls = makePlayer()
        player.isReadyForPositionChange = function() return false end
        local worldManager, warpCalls = makeWorldManager({ Naoki = { actorId = 0x200, actorName = 'Naoki' } })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Naoki')

        assert(#warpCalls == 0, 'goto should not warp a not-ready caller')
        assert(#calls == 1 and calls[1][1] == bahamut.messageType.SYSTEM_ERROR and calls[1][2] == '[goto] ' and
            calls[1][3] == 'You are not ready to move. Retry shortly.',
            'goto should send one readiness refusal')
    end)

    it('echoes leave the duty first and does not warp while in a content group', function()
        local command, env = loadCommand('scripts/commands/gm/goto.lua')
        local player, calls = makePlayer(42)
        local resolvedTarget = { actorId = 0x200, actorName = 'Naoki' }
        local worldManager, warpCalls = makeWorldManager({ Naoki = resolvedTarget })
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 'Naoki')

        assert(#warpCalls == 0, 'goto should not warp while in a content group')
        assert(#calls == 1, 'goto should send exactly one message while in a content group')
        assert(calls[1][3] == 'Leave the duty first.', 'goto duty-refusal text mismatch, got ' .. calls[1][3])
    end)
end)

describe('GM gotoid command', function()
    local function makePlayer(contentGroupId)
        local calls = {}
        local player =
        {
            actorId = 0x100,
            sendMessage = function(_self, msgType, sender, message)
                table.insert(calls, { msgType, sender, message })
            end,
            getContentGroupId = function() return contentGroupId or 0 end,
            isReadyForPositionChange = function() return true end,
        }
        return player, calls
    end

    local function makeWorldManager()
        local warpCalls = {}
        local worldManager =
        {
            warpToActor = function(_self, actorId)
                table.insert(warpCalls, actorId)
            end,
        }
        return worldManager, warpCalls
    end

    it('echoes usage and never calls warpToActor when actorId is nil', function()
        local command, env = loadCommand('scripts/commands/gm/gotoid.lua')
        local player, calls = makePlayer()
        env.getWorldManager = function() error('gotoid usage should not call getWorldManager') end

        command.onTrigger(player, nil)

        assert(#calls == 2, 'gotoid usage should send the reason and the usage line')
        assert(calls[1][3] == 'Actor id must be a whole number of at least 1.',
            'gotoid reason text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == 'Usage: !gotoid <actor id>', 'gotoid usage text mismatch, got ' .. calls[2][3])
    end)

    it('calls warpToActor with the numeric actor id', function()
        local command, env = loadCommand('scripts/commands/gm/gotoid.lua')
        local player, calls = makePlayer()
        local worldManager, warpCalls = makeWorldManager()
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 12345)

        assert(#calls == 0, 'gotoid call should not echo a message')
        assert(#warpCalls == 1 and warpCalls[1] == 12345,
            'gotoid should call warpToActor with the numeric actor id')
    end)

    it('echoes usage and never calls warpToActor when actorId is negative', function()
        local command, env = loadCommand('scripts/commands/gm/gotoid.lua')
        local player, calls = makePlayer()
        env.getWorldManager = function() error('gotoid negative id should not call getWorldManager') end

        command.onTrigger(player, -1)

        assert(#calls == 2, 'gotoid negative id should send the reason and the usage line')
        assert(calls[1][3] == 'Actor id must be a whole number of at least 1 (got -1).',
            'gotoid negative id reason text mismatch, got ' .. calls[1][3])
        assert(calls[2][3] == 'Usage: !gotoid <actor id>', 'gotoid negative id usage text mismatch, got ' .. calls[2][3])
    end)

    it('refuses to warp while the caller is not ready', function()
        local command, env = loadCommand('scripts/commands/gm/gotoid.lua')
        local player, calls = makePlayer()
        player.isReadyForPositionChange = function() return false end
        local worldManager, warpCalls = makeWorldManager()
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 12345)

        assert(#warpCalls == 0, 'gotoid should not warp a not-ready caller')
        assert(#calls == 1 and calls[1][1] == bahamut.messageType.SYSTEM_ERROR and calls[1][2] == '[gotoid] ' and
            calls[1][3] == 'You are not ready to move. Retry shortly.',
            'gotoid should send one readiness refusal')
    end)

    it('echoes leave the duty first and does not warp while in a content group', function()
        local command, env = loadCommand('scripts/commands/gm/gotoid.lua')
        local player, calls = makePlayer(42)
        local worldManager, warpCalls = makeWorldManager()
        env.getWorldManager = function() return worldManager end

        command.onTrigger(player, 12345)

        assert(#warpCalls == 0, 'gotoid should not warp while in a content group')
        assert(#calls == 1, 'gotoid should send exactly one message while in a content group')
        assert(calls[1][3] == 'Leave the duty first.', 'gotoid duty-refusal text mismatch, got ' .. calls[1][3])
    end)
end)

describe('GM commands wired through the dispatcher', function()
    local sessionId = 0x100

    local function textAt(payload, offset, maxLen)
        local out = {}
        for i = 0, maxLen - 1 do
            local byte = payload[offset + i + 1]
            if not byte or byte == 0 then
                break
            end

            out[#out + 1] = string.char(byte)
        end

        return table.concat(out)
    end

    local function findByOpcode(clientSends, opcode)
        for i = 1, #clientSends do
            if clientSends[i].opcode == opcode then
                return clientSends[i]
            end
        end

        return nil
    end

    -- Decode a little-endian float from a zero-based payload offset.
    local function floatAt(payload, offset)
        local b0, b1, b2, b3 = payload[offset + 1], payload[offset + 2], payload[offset + 3], payload[offset + 4]
        local sign = (b3 >= 128) and -1 or 1
        local exponent = ((b3 % 128) * 2) + math.floor(b2 / 128)
        local mantissa = ((b2 % 128) * 65536) + (b1 * 256) + b0
        if exponent == 0 and mantissa == 0 then
            return 0.0
        end

        if exponent == 0 then
            return sign * mantissa * 2 ^ (-126 - 23)
        end

        return sign * (1 + mantissa / 8388608) * 2 ^ (exponent - 127)
    end

    it('!pos dispatches to the registry script and echoes the position', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pos dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!pos')
        assert(chatResult.succeeded,
            'pos dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'pos dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0, 0x20) == '[pos] ', 'pos echo sender should be "[pos] "')
        assert(textAt(echo.payload, 0x24, 0x100) == 'X:0.000 Y:0.000 Z:0.000 (Rotation: 0.000) Zone:131',
            'pos echo text mismatch')
    end)

    -- Ready cross-zone acceptance is covered by the native GM dispatch test.
    it('!pos refuses the Navmut cross-zone command when the target is not ready', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2, zoneId = 166 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pos movement dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!pos 487.445 18.531 672.244 190')
        assert(chatResult.succeeded,
            'Navmut pos command should process (error=' .. chatResult.errorName .. ')')
        assert(player:currentZoneId() == 166,
            'cross-zone Navmut pos command should preserve the zone before readiness')
        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'not-ready Navmut pos command should send a refusal')
        assert(textAt(echo.payload, 0x24, 0x100) == 'The target is not ready to move. Retry shortly.',
            'Navmut pos command should reach the readiness gate after argument validation')
    end)

    it('!pos appends the private area suffix through the dispatcher', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                sessionId = sessionId,
                gmLevel = 2,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 3,
            })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pos private-area dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!pos')
        assert(chatResult.succeeded,
            'pos private-area dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'pos private-area dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) ==
            'X:0.000 Y:0.000 Z:0.000 (Rotation: 0.000) Zone:131 PA:PrivateAreaMasterPast/3',
            'pos private-area echo text mismatch')
    end)

    it('!weather dalamud sets weather 8030 without changing the sky object', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 3 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'weather dalamud dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!weather dalamud')
        assert(chatResult.succeeded,
            'weather dalamud dispatch chat should process (error=' .. chatResult.errorName .. ')')

        assert(findByOpcode(chatResult.clientSends, 0x000d) ~= nil,
            'weather dalamud dispatch should emit a SetWeather packet')
        assert(findByOpcode(chatResult.clientSends, 0x0010) == nil,
            'weather dalamud dispatch must not emit a SetDalamud packet')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'weather dalamud dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'Weather set to 8030.',
            'weather dalamud echo text mismatch')
    end)

    it('!dalamud sets only scene state 1 through the dispatcher', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 3 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'dalamud dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!dalamud 1')
        assert(chatResult.succeeded,
            'dalamud dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local sceneState = findByOpcode(chatResult.clientSends, 0x0010)
        assert(sceneState ~= nil, 'dalamud dispatch should emit a SetDalamud packet')
        assert(sceneState.payload[1] == 1 and sceneState.payload[2] == 0
            and sceneState.payload[3] == 0 and sceneState.payload[4] == 0,
            'dalamud dispatch should write scene state 1')
        assert(findByOpcode(chatResult.clientSends, 0x000d) == nil,
            'dalamud dispatch must not emit a SetWeather packet')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'dalamud dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'Dalamud scene state set to 1.',
            'dalamud echo text mismatch')
    end)

    local function eventWorkOf(clientSends)
        local packet = findByOpcode(clientSends, 0x0196)
        return packet and packet.payload[3]
    end

    it('!calamity toggles the special-event work for the caller', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 4 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'calamity dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        for _, case in ipairs(
            {
                { chat = '!calamity on',  echo = 'Calamity mode set to on.',  work = 20 },
                { chat = '!calamity',     echo = 'Calamity mode is on.' },
                { chat = '!calamity off', echo = 'Calamity mode set to off.', work = 18 },
                { chat = '!calamity',     echo = 'Calamity mode is off.' },
            }) do
            local chatResult = player:sendChat(case.chat)
            assert(chatResult.succeeded, case.chat .. ' should process (error=' .. chatResult.errorName .. ')')
            local echo = findByOpcode(chatResult.clientSends, 0x0003)
            assert(echo ~= nil and textAt(echo.payload, 0x24, 0x100) == case.echo, case.chat .. ' echo mismatch')
            -- Event work is queued for every session, not returned with the chat.
            local queued = player:drainPendingSessionSends()
            assert(eventWorkOf(queued.clientSends) == case.work, case.chat .. ' event work mismatch')
        end
    end)

    it('denies !calamity below the permission-4 gate', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 3 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'calamity denial login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!calamity on')
        assert(chatResult.succeeded,
            'calamity denial chat should process (error=' .. chatResult.errorName .. ')')
        assert(findByOpcode(chatResult.clientSends, 0x0196) == nil,
            'calamity denial must not send event work')
        assert(findByOpcode(player:drainPendingSessionSends().clientSends, 0x0196) == nil,
            'calamity denial must not queue event work')
    end)

    it('denies !dalamud below the permission-3 gate', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 0 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'dalamud denial login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!dalamud 1')
        assert(chatResult.succeeded,
            'dalamud denial chat should process (error=' .. chatResult.errorName .. ')')

        assert(findByOpcode(chatResult.clientSends, 0x0010) == nil,
            'dalamud denial must not emit SetDalamud')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'dalamud denial should still echo a message')
        assert(textAt(echo.payload, 0x24, 0x100):find('You do not have permission to use this command.', 1, true) ~= nil,
            'dalamud denial should echo the permission-denied message')
    end)

    it('!zone leaves a private area to a public destination through the dispatcher', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2, zoneId = 244, privateArea = 'TestInnRoom', privateAreaType = 5 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'named destination private-area-out login should succeed (error=' .. loginResult.errorName .. ')')
        assert(player:currentPrivateAreaType() == 5,
            'named destination private-area-out fixture should start the caller in a private area')

        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = player:sendChat('!zone to:choco_limsa')
        assert(chatResult.succeeded,
            'named destination private-area-out dispatch chat should process (error=' .. chatResult.errorName .. ')')

        assert(player:currentZoneId() == bahamut.zone.LOWER_LA_NOSCEA,
            'named destination private-area-out dispatch should move the caller into the public destination zone')
        assert(player:currentPrivateAreaType() == 0,
            'named destination private-area-out dispatch should clear the private area')
    end)

    it('!instance enters a named private area through the dispatcher', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 3, zoneId = 155 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'instance private-area-in login should succeed (error=' .. loginResult.errorName .. ')')
        assert(player:currentPrivateAreaType() == 0,
            'instance private-area-in fixture should start the caller in public space')

        local chatResult = player:sendChat('!instance PrivateAreaMasterPast 1')
        assert(chatResult.succeeded,
            'instance private-area-in dispatch chat should process (error=' .. chatResult.errorName .. ')')

        assert(player:currentZoneId() == 155,
            'instance private-area-in dispatch should preserve the current zone')
        assert(player:currentPrivateAreaType() == 1,
            'instance private-area-in dispatch should set the requested private-area type')
    end)

    it('!instance tutorial-gridania creates the real starter content context', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                sessionId = sessionId,
                gmLevel = 3,
                zoneId = 155,
                mainSkill = 3,
                quests = { { id = 110006, phase = 50 } },
            })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'instance tutorial entry login should succeed (error=' .. loginResult.errorName .. ')')
        if player:hasQuest(110005) then
            local deleteResult = player:sendChat('!quest remove Sundered_Skies')
            assert(deleteResult.succeeded,
                'instance tutorial entry fixture cleanup should process (error='
                .. deleteResult.errorName .. ')')
        end

        assert(not player:hasQuest(110005),
            'instance tutorial entry fixture should remove the opening quest first')

        local chatResult = player:sendChat('!instance tutorial-gridania')
        assert(chatResult.succeeded,
            'instance tutorial entry should process (error=' .. chatResult.errorName .. ')')
        assert(player:hasQuest(110005),
            'instance tutorial entry should seed the temporary Sundered Skies context')
        assert(player:questPhase(110005) == 5,
            'instance tutorial entry should park Sundered Skies at content phase 5, got '
            .. tostring(player:questPhase(110005)))
        assert(player:currentZoneId() == 166,
            'instance tutorial entry should transfer the caller to Central Shroud content')
        assert(player:currentPrivateAreaType() == 1,
            'instance tutorial entry should enter the real private content area')

        local directorId = 0x65300002
        local startResult = player:startEvent(directorId, 'noticeEvent', 5)
        assert(startResult.succeeded,
            'instance tutorial director EventStart should process (error='
            .. startResult.errorName .. ')')
        local updateResult = player:updateEvent(directorId, 5)
        assert(updateResult.succeeded,
            'instance tutorial director EventUpdate should process (error='
            .. updateResult.errorName .. ')')
        assert(player:coroutineWaitSignal() == 'playerActive',
            'instance tutorial should park at its first playerActive signal')

        local winResult = player:sendChat('!instance win')
        assert(winResult.succeeded,
            'instance tutorial forced win should process (error=' .. winResult.errorName .. ')')
        assert(player:coroutineWaitTime() == 3.0,
            'forced win should bypass unfinished tutorial lessons and enter completion')
        player:advanceTime(3.0)
        player:advanceTime(2.0)
        player:startEvent(directorId, 'noticeEvent', 5)
        player:updateEvent(directorId, 5)

        assert(not player:hasQuest(110005),
            'instance tutorial completion should remove its temporary quest context')
    end)

    it('!raidprep ifrit_normal sets It Kills with Fire up at the raid step', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 3, mainSkill = 3 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'raidprep login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!raidprep ifrit_normal adder')
        assert(chatResult.succeeded,
            'raidprep should process (error=' .. chatResult.errorName .. ')')
        assert(player:questPhase(111616) == 5,
            'raidprep should grant the Twin Adder version at phase 5, got '
            .. tostring(player:questPhase(111616)))
        for _, name in ipairs(
            {
                'WindCrystal', 'WaterCrystal', 'EarthCrystal', 'LightningCrystal',
                'IceCrystal', 'FireCrystal', 'InfernoFlambeau',
            }) do
            assert(player:getCharVar('Quest[111616]' .. name) == 1,
                'raidprep should set quest flag ' .. name)
        end
    end)

    it('!raid ifrit_normal sets up a caller without the quest and enters the Bowl of Embers', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 3, mainSkill = 3 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'raid ifrit_normal login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!raid ifrit_normal')
        assert(chatResult.succeeded,
            'raid ifrit_normal should process (error=' .. chatResult.errorName .. ')')
        assert(player:questPhase(111416) == 5,
            'raid ifrit_normal should set up It Kills with Fire at phase 5, got '
            .. tostring(player:questPhase(111416)))
        assert(player:currentZoneId() == bahamut.zone.THE_BOWL_OF_EMBERS,
            'raid ifrit_normal should transfer the caller to the Bowl of Embers, got '
            .. tostring(player:currentZoneId()))
    end)

    describe('!raid party refusals', function()
        local function refusedMessages(key, partySize)
            local command, env = loadCommand('scripts/commands/gm/raid.lua')
            env.bahamut.instanceRaid = { defs = { [key] = { partySize = partySize } } }
            env.bahamut.itKillsWithFire =
            { maxPartySize = partySize, getHeldQuest = function() return nil end }
            local messages = {}
            local player =
            {
                getContentGroupId = function() return 0 end,
                getPrivateArea = function() return nil end,
                getPartyEntrants = function() return nil, 'memberNotReady', 0x2B4 end,
                sendMessage = function(_self, _messageType, _sender, message)
                    table.insert(messages, message)
                end,
            }
            command.onTrigger(player, key)
            return messages
        end

        for _, case in ipairs({ { 'garuda_hard', 8 }, { 'ifrit_normal', 4 } }) do
            it('names the reason and member when ' .. case[1] .. ' is refused', function()
                local messages = refusedMessages(case[1], case[2])
                assert(messages[1] == 'The party cannot enter: memberNotReady (member 0x2B4).',
                    case[1] .. ' should name the refusal reason and member, got ' .. tostring(messages[1]))
            end)
        end
    end)

    it('!instance fail dispatches the active content abort hook', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                sessionId = sessionId,
                gmLevel = 3,
                zoneId = 150,
                privateArea = 'SimpleContentMan0g101',
                privateAreaType = 1,
                quests = { { id = 110006, phase = 65 } },
            })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'instance failure login should succeed (error=' .. loginResult.errorName .. ')')

        local directorId = player:seedDirector('Quest/QuestDirectorMan0g101')
        assert(directorId ~= 0, 'instance failure should seed its content director')
        player:seedContentArea(directorId, 'SimpleContentMan0g101')

        local chatResult = player:sendChat('!instance fail')
        assert(chatResult.succeeded,
            'instance failure dispatch should process (error=' .. chatResult.errorName .. ')')
        assert(player:currentZoneId() == 150,
            'instance failure should preserve the escort parent zone')
        assert(player:currentPrivateAreaType() == 0,
            'instance failure should run onAbort and return the caller to public space')
    end)

    it('!zone <zone code> resolves through the real getZoneIdByName binding', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'zone display-name dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        -- Zone 155 is registered as Gridania for the real binding lookup.
        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = player:sendChat('!zone fst0Town01')
        assert(chatResult.succeeded,
            'zone display-name dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo == nil,
            'zone display-name dispatch should not echo an unknown-zone message, got '
            .. (echo and textAt(echo.payload, 0x24, 0x100) or 'nil'))
    end)

    it('!zone to:<shortcut> dispatches without a permission denial or usage echo', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'warp shortcut dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = player:sendChat('!zone to:choco_limsa')
        assert(chatResult.succeeded,
            'warp shortcut dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        if echo ~= nil then
            local text = textAt(echo.payload, 0x24, 0x100)
            assert(text:find('You do not have permission', 1, true) == nil,
                'warp shortcut dispatch should not be permission-denied')
            assert(text:find('Unknown location', 1, true) == nil,
                'warp shortcut dispatch should resolve the chocobo exit shortcut')
            assert(text:find('Usage:', 1, true) == nil,
                'warp shortcut dispatch should not fall back to usage')
        end
    end)

    it('!speed publishes an absolute speed through the dispatcher', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'speed dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!speed 3')
        assert(chatResult.succeeded,
            'speed dispatch chat should process (error=' .. chatResult.errorName .. ')')

        assert(player.speedMultiplier == 1.0,
            'absolute speed must not retain a multiplier')
        assert(findByOpcode(chatResult.clientSends, 0x00d0) ~= nil,
            'speed dispatch should emit a SetActorSpeed packet')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'speed dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'Movement speed set to 3.', 'speed dispatch echo text mismatch')
    end)

    it('!speed reset restores the normal profile through the dispatcher', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'speed reset dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        player:sendChat('!speed 3')
        local chatResult = player:sendChat('!speed reset')
        assert(chatResult.succeeded,
            'speed reset dispatch chat should process (error=' .. chatResult.errorName .. ')')

        assert(player.speedMultiplier == 1.0,
            'speed reset dispatch should restore the session multiplier to 1x, got ' .. tostring(player.speedMultiplier))

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'speed reset dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'Movement speed reset to default.', 'speed reset dispatch echo text mismatch')
    end)

    it('!release with no name releases the caller and echoes confirmation', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'release self dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!release')
        assert(chatResult.succeeded,
            'release self dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'release self dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'Released yourself.', 'release self echo text mismatch')

        -- EndEvent must reach a caller without server current-event state.
        assert(findByOpcode(chatResult.clientSends, 0x0131) ~= nil,
            'release self dispatch should still unlock the caller with an EndEvent')
    end)

    it('!release <name> unlocks a target stuck client-side with no server currentEvent', function()
        local app = bahamut.test.newApplication()
        local gm = app:newPlayer({ sessionId = sessionId, name = 'Warden', gmLevel = 2 })
        local target = app:newPlayer({ sessionId = sessionId + 1, name = 'Naoki', gmLevel = 0 })

        local gmLogin = gm:login()
        assert(gmLogin.succeeded, 'release no-event dispatch GM login should succeed (error=' .. gmLogin.errorName .. ')')
        local targetLogin = target:login()
        assert(targetLogin.succeeded,
            'release no-event dispatch target login should succeed (error=' .. targetLogin.errorName .. ')')

        -- Model a failed hook that left no server current-event state.
        local chatResult = gm:sendChat('!release Naoki')
        assert(chatResult.succeeded,
            'release no-event dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'release no-event dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'Released Naoki.', 'release no-event echo text mismatch')
        assert(findByOpcode(chatResult.clientSends, 0x0131) == nil,
            'release no-event dispatch must not route the target EndEvent packet to the caller')

        assert(target:hasPendingSessionSends(),
            'release no-event dispatch should stage the EndEvent packet on the target session')
        local targetDrain = target:drainPendingSessionSends()
        assert(targetDrain.succeeded,
            'release no-event dispatch target drain should process (error=' .. targetDrain.errorName .. ')')
        assert(findByOpcode(targetDrain.clientSends, 0x0131) ~= nil,
            'release no-event dispatch should still deliver an EndEvent unlock to the target session')
    end)

    it('!release <name> resolves a second session by name and releases it through the dispatcher', function()
        local app = bahamut.test.newApplication()
        local gm = app:newPlayer({ sessionId = sessionId, name = 'Warden', gmLevel = 2 })
        local target = app:newPlayer({ sessionId = sessionId + 1, name = 'Naoki', gmLevel = 0 })

        local gmLogin = gm:login()
        assert(gmLogin.succeeded, 'release named dispatch GM login should succeed (error=' .. gmLogin.errorName .. ')')
        local targetLogin = target:login()
        assert(targetLogin.succeeded,
            'release named dispatch target login should succeed (error=' .. targetLogin.errorName .. ')')

        -- Seed target event state so EndEvent routing is observable.
        target:seedCurrentEvent(0x45300001, 'talkDefault', 1)

        local chatResult = gm:sendChat('!release Naoki')
        assert(chatResult.succeeded,
            'release named dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'release named dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'Released Naoki.', 'release named echo text mismatch')
        assert(findByOpcode(chatResult.clientSends, 0x0131) == nil,
            'release named dispatch must not route the target EndEvent packet to the caller')

        assert(target:hasPendingSessionSends(),
            'release named dispatch should stage the EndEvent packet on the target session')
        local targetDrain = target:drainPendingSessionSends()
        assert(targetDrain.succeeded,
            'release named dispatch target drain should process (error=' .. targetDrain.errorName .. ')')
        assert(findByOpcode(targetDrain.clientSends, 0x0131) ~= nil,
            'release named dispatch should deliver EndEvent to the target session')

        local postReleaseEvent = target:runEventFunction('onTalk')
        assert(not postReleaseEvent.succeeded,
            'release named dispatch should clear the target event state so runEventFunction fails')
    end)

    it('!goto <name> moves the caller to a same-zone target position', function()
        local app = bahamut.test.newApplication()
        local gm = app:newPlayer({ sessionId = sessionId, name = 'Warden', gmLevel = 2 })
        local target = app:newPlayer({ sessionId = sessionId + 1, name = 'Naoki', gmLevel = 0 })

        local gmLogin = gm:login()
        assert(gmLogin.succeeded, 'goto dispatch GM login should succeed (error=' .. gmLogin.errorName .. ')')
        local targetLogin = target:login()
        assert(targetLogin.succeeded,
            'goto dispatch target login should succeed (error=' .. targetLogin.errorName .. ')')

        assert(gm:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = gm:sendChat('!goto Naoki')
        assert(chatResult.succeeded, 'goto dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local move = findByOpcode(chatResult.clientSends, 0x00ce)
        assert(move ~= nil, 'goto dispatch should send a SetActorPosition packet')
        assert(gm:currentZoneId() == target:currentZoneId(),
            'goto dispatch should leave the caller in the target zone')
    end)

    it('!goto <name> moves the caller when the chat packet carries stale trailing bytes', function()
        local app = bahamut.test.newApplication()
        local gm = app:newPlayer({ sessionId = sessionId, name = 'Warden', gmLevel = 2 })
        local target = app:newPlayer({ sessionId = sessionId + 1, name = 'Limsatwo Test', gmLevel = 0 })

        local gmLogin = gm:login()
        assert(gmLogin.succeeded,
            'goto padded-name GM login should succeed (error=' .. gmLogin.errorName .. ')')
        local targetLogin = target:login()
        assert(targetLogin.succeeded,
            'goto padded-name target login should succeed (error=' .. targetLogin.errorName .. ')')

        assert(gm:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = gm:sendChat('!goto Limsatwo Test', 'stale')
        assert(chatResult.succeeded,
            'goto padded-name chat should process (error=' .. chatResult.errorName .. ')')

        local move = findByOpcode(chatResult.clientSends, 0x00ce)
        assert(move ~= nil,
            'goto padded-name dispatch should still send a SetActorPosition packet, not a not-found echo')
        assert(gm:currentZoneId() == target:currentZoneId(),
            'goto padded-name dispatch should leave the caller in the target zone')
    end)

    it('!goto <name> changes zone when the target is in a different zone', function()
        local app = bahamut.test.newApplication()
        local gm = app:newPlayer({ sessionId = sessionId, name = 'Warden', gmLevel = 2 })
        local target = app:newPlayer({ sessionId = sessionId + 1, name = 'Naoki', gmLevel = 0, zoneId = 133 })

        local gmLogin = gm:login()
        assert(gmLogin.succeeded, 'goto cross-zone GM login should succeed (error=' .. gmLogin.errorName .. ')')
        local targetLogin = target:login()
        assert(targetLogin.succeeded,
            'goto cross-zone target login should succeed (error=' .. targetLogin.errorName .. ')')
        assert(gm:currentZoneId() ~= target:currentZoneId(), 'goto cross-zone fixture should start in different zones')

        assert(gm:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = gm:sendChat('!goto Naoki')
        assert(chatResult.succeeded,
            'goto cross-zone dispatch chat should process (error=' .. chatResult.errorName .. ')')

        assert(gm:currentZoneId() == 133, 'goto cross-zone dispatch should move the caller into the target zone')
    end)

    it('!goto <name> echoes leave the duty first and does not move while the caller is in a content group', function()
        local app = bahamut.test.newApplication()
        local gm = app:newPlayer({ sessionId = sessionId, name = 'Warden', gmLevel = 2 })
        local target = app:newPlayer({ sessionId = sessionId + 1, name = 'Naoki', gmLevel = 0, zoneId = 133 })

        local gmLogin = gm:login()
        assert(gmLogin.succeeded, 'goto duty gate GM login should succeed (error=' .. gmLogin.errorName .. ')')
        local targetLogin = target:login()
        assert(targetLogin.succeeded,
            'goto duty gate target login should succeed (error=' .. targetLogin.errorName .. ')')

        gm:setContentGroupId(1)

        local chatResult = gm:sendChat('!goto Naoki')
        assert(chatResult.succeeded, 'goto duty gate chat should process (error=' .. chatResult.errorName .. ')')

        assert(gm:currentZoneId() ~= 133, 'goto duty gate should not move the caller into the target zone')
        assert(findByOpcode(chatResult.clientSends, 0x00ce) == nil,
            'goto duty gate should not send a SetActorPosition packet')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'goto duty gate should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'Leave the duty first.', 'goto duty gate echo text mismatch')
    end)

    it('!goto <name> zone-changes out of a private area to reach a public target in the same zone', function()
        local app = bahamut.test.newApplication()
        local gm = app:newPlayer(
            {
                sessionId = sessionId,
                name = 'Warden',
                gmLevel = 2,
                privateArea = 'GmQuarters',
                privateAreaType = 5,
            })
        local target = app:newPlayer({ sessionId = sessionId + 1, name = 'Naoki', gmLevel = 0 })

        local gmLogin = gm:login()
        assert(gmLogin.succeeded, 'goto private-area-out GM login should succeed (error=' .. gmLogin.errorName .. ')')
        local targetLogin = target:login()
        assert(targetLogin.succeeded,
            'goto private-area-out target login should succeed (error=' .. targetLogin.errorName .. ')')
        assert(gm:currentZoneId() == target:currentZoneId(),
            'goto private-area-out fixture should start in the same zone id')
        assert(gm:currentPrivateAreaType() == 5, 'goto private-area-out fixture should start the caller in a private area')

        assert(gm:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = gm:sendChat('!goto Naoki')
        assert(chatResult.succeeded,
            'goto private-area-out dispatch chat should process (error=' .. chatResult.errorName .. ')')

        assert(gm:currentPrivateAreaType() == 0,
            'goto private-area-out dispatch should move the caller out of the private area into the public target')
    end)

    it('!goto <name> zone-changes into a private area to reach a target inside it', function()
        local app = bahamut.test.newApplication()
        local gm = app:newPlayer({ sessionId = sessionId, name = 'Warden', gmLevel = 2 })
        local target = app:newPlayer(
            {
                sessionId = sessionId + 1,
                name = 'Naoki',
                gmLevel = 0,
                privateArea = 'NaokiQuarters',
                privateAreaType = 3,
            })

        local gmLogin = gm:login()
        assert(gmLogin.succeeded, 'goto private-area-in GM login should succeed (error=' .. gmLogin.errorName .. ')')
        local targetLogin = target:login()
        assert(targetLogin.succeeded,
            'goto private-area-in target login should succeed (error=' .. targetLogin.errorName .. ')')
        assert(gm:currentZoneId() == target:currentZoneId(),
            'goto private-area-in fixture should start in the same zone id')
        assert(gm:currentPrivateAreaType() == 0, 'goto private-area-in fixture should start the caller in public space')

        assert(gm:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = gm:sendChat('!goto Naoki')
        assert(chatResult.succeeded,
            'goto private-area-in dispatch chat should process (error=' .. chatResult.errorName .. ')')

        assert(gm:currentPrivateAreaType() == 3,
            'goto private-area-in dispatch should move the caller into the target private area')
    end)

    it('!goto <name> echoes a not-found reason on a resolution miss', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded, 'goto miss dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        local chatResult = player:sendChat('!goto Ghost')
        assert(chatResult.succeeded, 'goto miss dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'goto miss dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'Player "Ghost" is not connected in this world.', 'goto miss echo text mismatch')
    end)

    it('!gotoid <id> moves the caller to a same-zone actor position', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded, 'gotoid dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        app:registerMob({ actorId = 0x900001, zoneId = 131, homeX = 500.000, homeY = 10.000, homeZ = -300.000 })

        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = player:sendChat('!gotoid 9437185')
        assert(chatResult.succeeded, 'gotoid dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local move = findByOpcode(chatResult.clientSends, 0x00ce)
        assert(move ~= nil, 'gotoid dispatch should send a SetActorPosition packet')
        assert(floatAt(move.payload, 8) == 500, 'gotoid dispatch x mismatch, got ' .. tostring(floatAt(move.payload, 8)))
        assert(floatAt(move.payload, 12) == 10, 'gotoid dispatch y mismatch, got ' .. tostring(floatAt(move.payload, 12)))
        assert(floatAt(move.payload, 16) == -300, 'gotoid dispatch z mismatch, got ' .. tostring(floatAt(move.payload, 16)))
    end)

    it('!gotoid <id> changes zone when the actor is in a different zone', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'gotoid cross-zone dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        app:registerMob({ actorId = 0x900002, zoneId = 133, homeX = 100.000, homeY = 0.000, homeZ = 100.000 })

        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = player:sendChat('!gotoid 9437186')
        assert(chatResult.succeeded,
            'gotoid cross-zone dispatch chat should process (error=' .. chatResult.errorName .. ')')

        assert(player:currentZoneId() == 133, 'gotoid cross-zone dispatch should move the caller into the actor zone')
    end)

    it('!gotoid <id> echoes unable to find actor on an unknown id', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'gotoid unknown dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = player:sendChat('!gotoid 999999')
        assert(chatResult.succeeded,
            'gotoid unknown dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo ~= nil, 'gotoid unknown dispatch should send a SendMessage echo')
        assert(textAt(echo.payload, 0x24, 0x100) == 'unable to find actor 999999', 'gotoid unknown echo text mismatch')
    end)

    it('!gotoid <id> resolves via a script actor class id when no runtime actor matches', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'gotoid class id dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        app:registerScriptActor({ actorClassId = 1600056, uniqueId = 'Wysslorh', zoneId = 131, x = 500.000, y = 10.000, z = -300.000 })

        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = player:sendChat('!gotoid 1600056')
        assert(chatResult.succeeded,
            'gotoid class id dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local move = findByOpcode(chatResult.clientSends, 0x00ce)
        assert(move ~= nil, 'gotoid class id dispatch should send a SetActorPosition packet')
        assert(floatAt(move.payload, 8) == 500, 'gotoid class id dispatch x mismatch, got ' .. tostring(floatAt(move.payload, 8)))
        assert(floatAt(move.payload, 12) == 10, 'gotoid class id dispatch y mismatch, got ' .. tostring(floatAt(move.payload, 12)))
        assert(floatAt(move.payload, 16) == -300, 'gotoid class id dispatch z mismatch, got ' .. tostring(floatAt(move.payload, 16)))
    end)

    it('!gotoid <id> picks the caller-zone script actor when the class id spawns in multiple zones', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'gotoid class id tie-break login should succeed (error=' .. loginResult.errorName .. ')')

        app:registerScriptActor({ actorClassId = 1600056, uniqueId = 'wysslorh_other', zoneId = 133, x = 1.000, y = 1.000, z = 1.000 })
        app:registerScriptActor({ actorClassId = 1600056, uniqueId = 'Wysslorh', zoneId = 131, x = 500.000, y = 10.000, z = -300.000 })

        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = player:sendChat('!gotoid 1600056')
        assert(chatResult.succeeded,
            'gotoid class id tie-break chat should process (error=' .. chatResult.errorName .. ')')

        local move = findByOpcode(chatResult.clientSends, 0x00ce)
        assert(move ~= nil, 'gotoid class id tie-break should send a SetActorPosition packet')
        assert(floatAt(move.payload, 8) == 500,
            'gotoid class id tie-break should prefer the caller-zone spawn, got x=' .. tostring(floatAt(move.payload, 8)))
    end)

    it('!goto <own name> resolves the caller on a single-player server', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2, name = 'Limsatwo Test' })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'goto self dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local chatResult = player:sendChat('!goto Limsatwo Test')
        assert(chatResult.succeeded,
            'goto self dispatch chat should process (error=' .. chatResult.errorName .. ')')

        local echo = findByOpcode(chatResult.clientSends, 0x0003)
        assert(echo == nil,
            'goto self dispatch should resolve getPCInWorld and not echo player-not-found, got '
            .. (echo and textAt(echo.payload, 0x24, 0x100) or 'nil'))
    end)

    it('!addcurrency and !delcurrency resolve currency names through the dispatcher', function()
        local app         = bahamut.test.newApplication()
        local player      = app:newPlayer({ sessionId = sessionId, gmLevel = 3 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'currency name dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        local function echoOf(line)
            local chatResult = player:sendChat(line)
            assert(chatResult.succeeded, line .. ' should process (error=' .. chatResult.errorName .. ')')
            local echo = findByOpcode(chatResult.clientSends, 0x0003)
            assert(echo ~= nil, line .. ' should echo a result')
            return textAt(echo.payload, 0x24, 0x100)
        end

        local added = echoOf('!addcurrency fire_crystal 3')
        assert(added:find('Added 3 x ', 1, true) == 1 and added:find('1000009', 1, true),
            'underscore name add mismatch, got ' .. added)
        local quoted = echoOf('!addcurrency "Fire Crystal" 2')
        assert(quoted:find('Added 2 x ', 1, true) == 1 and quoted:find('1000009', 1, true),
            'quoted name add mismatch, got ' .. quoted)
        local removed = echoOf('!delcurrency fire_crystal 5')
        assert(removed:find('Requested removal of 5 x ', 1, true) == 1 and removed:find('1000009', 1, true),
            'name removal mismatch, got ' .. removed)
        local unknown = echoOf('!addcurrency fire_cristal 1')
        assert(unknown == 'Unknown currency "fire_cristal".', 'unknown name refusal mismatch, got ' .. unknown)
    end)
end)
