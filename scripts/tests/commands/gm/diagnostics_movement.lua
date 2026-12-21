-----------------------------------
-- Spec: GM Diagnostics Movement
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/spawn.lua')

local function newSandboxEnv()
    local env = {}
    for _, name in ipairs(
        {
            'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
            'select', 'string', 'table', 'math', 'print', 'assert',
            'setmetatable', 'getmetatable', 'unpack',
        }) do
        env[name] = _G[name]
    end

    -- Real message-channel vocabulary; converted commands read it at run time.
    env.bahamut                          = { messageType = bahamut.messageType, gameMessage = bahamut.gameMessage, spawn = bahamut.spawn }
    env._G                               = env
    local gmCommandsChunk, gmCommandsErr = loadfile('scripts/globals/gm_commands.lua')
    assert(gmCommandsChunk, 'failed to load gm commands: ' .. tostring(gmCommandsErr))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    return env
end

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

describe('GM diagnostics and movement command modules', function()
    local function makeMessages()
        local messages = {}
        return messages, function(_self, messageType, sender, message)
            table.insert(messages, { messageType, sender, message })
        end
    end

    it('movement commands reject non-finite numbers before dispatch', function()
        local cases =
        {
            { input = '1e309',  value = math.huge },
            { input = '-1e309', value = -math.huge },
            { input = 'nan',    value = 0 / 0 },
        }

        for _, case in ipairs(cases) do
            local nativeTonumber = tonumber
            local nudge, nudgeEnv = loadCommand('scripts/commands/gm/nudge.lua')
            local nudgeMessages, nudgeSendMessage = makeMessages()
            local nudgeMoves = {}
            nudgeEnv.tonumber = function(value)
                return value == 'nan' and case.value or nativeTonumber(value)
            end
            nudgeEnv.getWorldManager = function()
                return
                {
                    movePlayerInZone = function(_self, ...)
                        table.insert(nudgeMoves, { ... })
                    end,
                }
            end
            nudge.onTrigger({ sendMessage = nudgeSendMessage }, case.input, nil)
            assert(#nudgeMoves == 0, 'nudge must not dispatch a non-finite distance')
            assert(nudgeMessages[1][3] == 'Distance must be a finite number.',
                'nudge should report a specific non-finite distance error')

            local nudgenpc, nudgenpcEnv = loadCommand('scripts/commands/gm/nudgenpc.lua')
            local nudgenpcMessages, nudgenpcSendMessage = makeMessages()
            local npcMoves = {}
            nudgenpcEnv.tonumber = function(value)
                return value == 'nan' and case.value or nativeTonumber(value)
            end
            local target =
            {
                moveTo = function(_self, ...)
                    table.insert(npcMoves, { ... })
                end,
            }
            nudgenpc.onTrigger(
                {
                    getCursorTarget = function() return target end,
                    sendMessage = nudgenpcSendMessage,
                }, case.input, nil)
            assert(#npcMoves == 0, 'nudgenpc must not dispatch a non-finite distance')
            assert(nudgenpcMessages[1][3] == 'Distance must be a finite number.',
                'nudgenpc should report a specific non-finite distance error')
        end
    end)

    it('getinfo reports position, actor id, and class data', function()
        local command = loadCommand('scripts/commands/gm/getinfo.lua')
        local messages, sendMessage = makeMessages()
        local target =
        {
            className = 'Monster',
            getPos = function() return { [0] = 1.5, [1] = 2.5, [2] = 3.5, [3] = 0.75, [4] = 23001 } end,
            getID = function() return 0x100B0001 end,
            getActorClassId = function() return 1000123 end,
        }
        local player =
        {
            getCursorTarget = function() return target end,
            sendMessage = sendMessage,
        }

        command.onTrigger(player)

        assert(#messages == 4, 'getinfo should send four messages')
        assert(messages[1][3]:find('1.500, 2.500, 3.500 - 0.750', 1, true) ~= nil,
            'getinfo should print the target position')
        assert(messages[2][3] == 'Actor ID: 0x100B0001', 'getinfo actor id mismatch')
        assert(messages[3][3] == 'Class Name: Monster', 'getinfo class name mismatch')
        assert(messages[4][3] == 'Class ID: 1000123', 'getinfo class id mismatch')
    end)

    it('getvar and checklocalvar fall back from a selected player to the caller', function()
        local getvar = loadCommand('scripts/commands/gm/getvar.lua')
        local checklocalvar = loadCommand('scripts/commands/gm/checklocalvar.lua')
        local messages, sendMessage = makeMessages()
        local selected =
        {
            className = 'Player',
            getName = function() return 'Selected Player' end,
            getCharVar = function(_self, name)
                assert(name == 'known', 'getvar should pass the selected variable name')
                return 42
            end,
            getLocalVar = function(_self, name)
                assert(name == 'knownLocal', 'checklocalvar should pass the selected variable name')
                return 99
            end,
        }
        local player =
        {
            getName = function() return 'Calling Player' end,
            getCursorTarget = function() return selected end,
            getCharVar = function(_self, name)
                assert(name == 'selfKnown', 'getvar should pass the caller variable name')
                return 7
            end,
            getLocalVar = function(_self, name)
                assert(name == 'selfKnownLocal', 'checklocalvar should pass the caller variable name')
                return 8
            end,
            sendMessage = sendMessage,
        }

        getvar.onTrigger(player, 'known')
        checklocalvar.onTrigger(player, 'knownLocal')
        player.getCursorTarget = function() return nil end
        getvar.onTrigger(player, 'selfKnown')
        checklocalvar.onTrigger(player, 'selfKnownLocal')

        assert(#messages == 4, 'var commands should send one message per read')
        assert(messages[1][3] == "Selected Player's character variable 'known': 42",
            'selected getvar output mismatch')
        assert(messages[2][3] == "Selected Player's local variable 'knownLocal': 99",
            'selected checklocalvar output mismatch')
        assert(messages[3][3] == "Calling Player's character variable 'selfKnown': 7",
            'caller getvar output mismatch')
        assert(messages[4][3] == "Calling Player's local variable 'selfKnownLocal': 8",
            'caller checklocalvar output mismatch')
    end)

    it('getvar and checklocalvar preserve a two-word explicit player name', function()
        local getvar, getvarEnv = loadCommand('scripts/commands/gm/getvar.lua')
        local checklocalvar, checklocalvarEnv = loadCommand('scripts/commands/gm/checklocalvar.lua')
        local messages, sendMessage = makeMessages()
        local target =
        {
            getName = function() return 'Limsatwo Test' end,
            getCharVar = function(_self, name) return name == 'known' and 42 or 0 end,
            getLocalVar = function(_self, name) return name == 'knownLocal' and 99 or 0 end,
        }
        local function worldManager()
            return
            {
                getPCInWorld = function(_self, name)
                    assert(name == 'Limsatwo Test', 'variable target name should remain complete')
                    return target
                end,
            }
        end
        getvarEnv.getWorldManager = worldManager
        checklocalvarEnv.getWorldManager = worldManager
        local player = { sendMessage = sendMessage }

        getvar.onTrigger(player, 'known Limsatwo Test')
        checklocalvar.onTrigger(player, 'knownLocal Limsatwo Test')

        assert(#messages == 2, 'explicit variable reads should send one message each')
        assert(messages[1][3]:find("'known': 42", 1, true) ~= nil, 'named getvar output mismatch')
        assert(messages[2][3]:find("'knownLocal': 99", 1, true) ~= nil,
            'named checklocalvar output mismatch')
    end)

    -- A caller with a selected target; players maps names to world-player handles.
    local function makeListingCaller(env, sendMessage, cursorTarget, players)
        env.getWorldManager = function()
            return { getPCInWorld = function(_self, name) return (players or {})[name] end }
        end

        return
        {
            actorId = 1,
            getName = function() return 'Calling Player' end,
            getCursorTarget = function() return cursorTarget end,
            sendMessage = sendMessage,
            getLocalVars = function() return { { name = 'selfLatch', value = 1 } } end,
            statusEffects = { getEffects = function() return {} end },
        }
    end

    it('getlocalvars lists a named player, then the selected target, then the caller', function()
        local command, env = loadCommand('scripts/commands/gm/getlocalvars.lua')
        local messages, sendMessage = makeMessages()
        local named =
        {
            getName = function() return 'Limsa Test' end,
            getLocalVars = function() return { { name = 'alpha', value = 7 }, { name = 'beta', value = 4294967295 } } end,
        }
        local selected =
        {
            getName = function() return 'Selected Mob' end,
            getLocalVars = function() return { { name = 'gamma', value = 2 } } end,
        }
        local player = makeListingCaller(env, sendMessage, selected, { ['Limsa Test'] = named })

        command.onTrigger(player, 'Limsa Test')
        command.onTrigger(player, '')
        player.getCursorTarget = function() return nil end
        command.onTrigger(player, nil)

        local expected =
        {
            "Limsa Test's local variables: 2",
            'alpha = 7',
            'beta = 4294967295',
            "Selected Mob's local variables: 1",
            'gamma = 2',
            "Calling Player's local variables: 1",
            'selfLatch = 1',
        }
        assert(#messages == #expected, 'getlocalvars should print a count line and one line per variable')
        for i, text in ipairs(expected) do
            assert(messages[i][1] == bahamut.messageType.SYSTEM and messages[i][2] == '[getlocalvars] ' and
                messages[i][3] == text, 'getlocalvars line ' .. i .. ' mismatch: ' .. messages[i][3])
        end
    end)

    it('getlocalvars says so for an empty list and a target without the method', function()
        local command, env = loadCommand('scripts/commands/gm/getlocalvars.lua')
        local messages, sendMessage = makeMessages()
        local empty =
        {
            getName = function() return 'Limsa Test' end,
            getLocalVars = function() return {} end,
        }
        local selected = { getName = function() return 'Selected Npc' end }
        local player = makeListingCaller(env, sendMessage, selected, { ['Limsa Test'] = empty })

        command.onTrigger(player, 'Limsa Test')
        command.onTrigger(player, '')

        assert(#messages == 2, 'each case should print one line')
        assert(messages[1][1] == bahamut.messageType.SYSTEM and messages[1][3] == 'Limsa Test has no local variables.',
            'empty list mismatch: ' .. messages[1][3])
        assert(messages[2][3] == 'Selected Npc has no local variables to list.',
            'missing method mismatch: ' .. messages[2][3])
    end)

    it('getlocalvars refuses a player who is not on this map process', function()
        local command, env = loadCommand('scripts/commands/gm/getlocalvars.lua')
        local messages, sendMessage = makeMessages()
        local player = makeListingCaller(env, sendMessage, nil)

        command.onTrigger(player, 'Nobody Here')

        assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
            messages[1][3] == 'Nobody Here is not on this map process.',
            'an unknown player should be a state refusal')
    end)

    it('geteffects lists a named player, then the selected target, with the fields in order', function()
        local command, env = loadCommand('scripts/commands/gm/geteffects.lua')
        local messages, sendMessage = makeMessages()
        local named =
        {
            getName = function() return 'Limsa Test' end,
            statusEffects =
            {
                getEffects = function()
                    return
                    {
                        {
                            id = 200015,
                            statusId = 15,
                            tier = 1,
                            magnitude = 25,
                            remainingMs = 12500,
                            nextTickMs = 1500,
                            sourceActorId = 0x100B0001,
                        },
                        {
                            id = 200016,
                            statusId = 16,
                            tier = 2,
                            magnitude = 0.5,
                            remainingMs = 9000,
                            nextTickMs = 0,
                            sourceActorId = 0,
                        },
                    }
                end,
            },
        }
        local selected =
        {
            getName = function() return 'Selected Mob' end,
            statusEffects =
            {
                getEffects = function()
                    return
                    {
                        {
                            id = 200001,
                            statusId = 1,
                            tier = 1,
                            magnitude = 1,
                            remainingMs = 500,
                            nextTickMs = 0,
                            sourceActorId = 0x5,
                        },
                    }
                end,
            },
        }
        local player = makeListingCaller(env, sendMessage, selected, { ['Limsa Test'] = named })

        command.onTrigger(player, 'Limsa Test')
        command.onTrigger(player, '')

        local expected =
        {
            "Limsa Test's status effects: 2",
            'Effect 200015 (status 15): tier 1, magnitude 25, remaining 12.5s, next tick 1.5s, source 0x100B0001',
            'Effect 200016 (status 16): tier 2, magnitude 0.5, remaining 9.0s, next tick 0.0s, source 0x0',
            "Selected Mob's status effects: 1",
            'Effect 200001 (status 1): tier 1, magnitude 1, remaining 0.5s, next tick 0.0s, source 0x5',
        }
        assert(#messages == #expected, 'geteffects should print a count line and one line per effect')
        for i, text in ipairs(expected) do
            assert(messages[i][1] == bahamut.messageType.SYSTEM and messages[i][2] == '[geteffects] ' and
                messages[i][3] == text, 'geteffects line ' .. i .. ' mismatch: ' .. messages[i][3])
        end
    end)

    it('geteffects says so for an empty list, the caller default and a target without effects', function()
        local command, env = loadCommand('scripts/commands/gm/geteffects.lua')
        local messages, sendMessage = makeMessages()
        local bare = { getName = function() return 'Limsa Test' end }
        local player = makeListingCaller(env, sendMessage, nil, { ['Limsa Test'] = bare })

        command.onTrigger(player, nil)
        command.onTrigger(player, 'Limsa Test')
        command.onTrigger(player, 'Nobody Here')

        assert(#messages == 3, 'each case should print one line')
        assert(messages[1][1] == bahamut.messageType.SYSTEM and
            messages[1][3] == 'Calling Player has no status effects.',
            'empty list mismatch: ' .. messages[1][3])
        assert(messages[2][1] == bahamut.messageType.SYSTEM_ERROR and
            messages[2][3] == 'Limsa Test has no status effects to list.',
            'missing handle mismatch: ' .. messages[2][3])
        assert(messages[3][1] == bahamut.messageType.SYSTEM_ERROR and
            messages[3][3] == 'Nobody Here is not on this map process.',
            'an unknown player should be a state refusal: ' .. messages[3][3])
    end)

    it('nudge moves the caller along facing and supports vertical movement', function()
        local command, env = loadCommand('scripts/commands/gm/nudge.lua')
        local messages, sendMessage = makeMessages()
        local moves = {}
        local player =
        {
            getPos = function() return { [0] = 10, [1] = 20, [2] = 30, [3] = 0, [4] = 23001 } end,
            isReadyForPositionChange = function() return true end,
            sendMessage = sendMessage,
        }
        env.getWorldManager = function()
            return
            {
                movePlayerInZone = function(_self, ...)
                    table.insert(moves, { ... })
                end,
            }
        end

        command.onTrigger(player, '5', nil)
        command.onTrigger(player, '2', 'up')

        assert(#moves == 2, 'nudge should move once per valid call')
        assert(math.abs(moves[1][2] - 10) < 0.0001 and math.abs(moves[1][4] - 35) < 0.0001,
            'forward nudge should follow rotation zero')
        assert(moves[2][3] == 22, 'up nudge should increase y')
        assert(#messages == 2 and messages[1][1] == 32, 'nudge should confirm on the system channel')
    end)

    it('nudge refuses to move the caller while it is not ready', function()
        local command, env = loadCommand('scripts/commands/gm/nudge.lua')
        local messages, sendMessage = makeMessages()
        local player =
        {
            getPos = function() return { [0] = 10, [1] = 20, [2] = 30, [3] = 0, [4] = 23001 } end,
            isReadyForPositionChange = function() return false end,
            sendMessage = sendMessage,
        }
        env.getWorldManager = function() error('a not-ready nudge must not reach the world manager') end

        command.onTrigger(player, '5', nil)

        assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and messages[1][2] == '[nudge] ' and
            messages[1][3] == 'You are not ready to move. Retry shortly.',
            'nudge should send one readiness refusal')
    end)

    it('nudgenpc moves the selected actor through its position binding', function()
        local command = loadCommand('scripts/commands/gm/nudgenpc.lua')
        local messages, sendMessage = makeMessages()
        local moves = {}
        local target =
        {
            actorName = 'Sewer_Mole',
            getPos = function() return { [0] = 10, [1] = 20, [2] = 30, [3] = 0, [4] = 23001 } end,
            moveTo = function(_self, ...)
                table.insert(moves, { ... })
            end,
        }
        local player =
        {
            getCursorTarget = function() return target end,
            sendMessage = sendMessage,
        }

        command.onTrigger(player, '3', 'left')

        assert(#moves == 1, 'nudgenpc should move the target once')
        assert(math.abs(moves[1][1] - 13) < 0.0001 and math.abs(moves[1][3] - 30) < 0.0001,
            'left nudge should offset perpendicular to facing')
        assert(moves[1][4] == 0 and moves[1][5] == 2, 'nudgenpc should preserve facing and use move state 2')
        assert(#messages == 1 and messages[1][2] == '[nudgenpc] ', 'nudgenpc should confirm its move')
    end)

    it('dispatches current-target diagnostics through the real Lua host', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 1 })
        app:registerMob(
            {
                actorId = 0x900001,
                classId = 1000123,
                zoneId = 131,
                homeX = 11.000,
                homeY = 12.000,
                homeZ = 13.000,
                homeRotation = 0.750,
            })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'diagnostics dispatch login should succeed (error=' .. loginResult.errorName .. ')')
        local engageResult = player:engage(0x900001)
        assert(engageResult.succeeded,
            'diagnostics target selection should succeed (error=' .. engageResult.errorName .. ')')

        local getinfoResult = player:sendChat('!getinfo')
        assert(getinfoResult.succeeded,
            'getinfo dispatch should succeed (error=' .. getinfoResult.errorName .. ')')
        local getinfoEcho = findByOpcode(getinfoResult.clientSends, 0x0003)
        assert(getinfoEcho ~= nil, 'getinfo dispatch should send diagnostic echoes')
        assert(textAt(getinfoEcho.payload, 0x24, 0x100):find('11.000, 12.000, 13.000', 1, true) ~= nil,
            'getinfo dispatch should report the resolved target position')
    end)

    it('dispatches variable reads through the selected player snapshot', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 1 })
        local target = app:newPlayer({ sessionId = 0x200, name = 'Limsatwo Test' })
        assert(player:login().succeeded, 'variable-read caller login should succeed')
        assert(target:login().succeeded, 'variable-read target login should succeed')
        target:seedCharVar('known', 42)
        target:seedLocalVar('knownLocal', 99)
        player:seedCurrentTarget(0x200)

        local getvarResult = player:sendChat('!getvar known')
        assert(getvarResult.succeeded, 'selected getvar dispatch should succeed')
        local getvarEcho = findByOpcode(getvarResult.clientSends, 0x0003)
        assert(getvarEcho ~= nil, 'selected getvar dispatch should send an echo')
        assert(textAt(getvarEcho.payload, 0x24, 0x100):find("Limsatwo Test's character variable 'known': 42", 1, true) ~= nil,
            'selected getvar should read the target character variable')

        local getlocalResult = player:sendChat('!checklocalvar knownLocal')
        assert(getlocalResult.succeeded, 'selected checklocalvar dispatch should succeed')
        local getlocalEcho = findByOpcode(getlocalResult.clientSends, 0x0003)
        assert(getlocalEcho ~= nil, 'selected checklocalvar dispatch should send an echo')
        assert(textAt(getlocalEcho.payload, 0x24, 0x100):find("Limsatwo Test's local variable 'knownLocal': 99", 1, true) ~= nil,
            'selected checklocalvar should read the target local variable')
    end)

    it('dispatches player and non-player movement through distinct wire actions', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 3 })
        app:registerMob(
            {
                actorId = 0x900002,
                classId = 1000124,
                zoneId = 131,
                homeX = 20.000,
                homeY = 30.000,
                homeZ = 40.000,
                homeRotation = 0.000,
            })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'movement dispatch login should succeed (error=' .. loginResult.errorName .. ')')

        assert(player:completeZoneIn().succeeded, 'the caller should finish zoning in before the move')
        local nudgeResult = player:sendChat('!nudge 5')
        assert(nudgeResult.succeeded,
            'nudge dispatch should succeed (error=' .. nudgeResult.errorName .. ')')
        local playerMove = findByOpcode(nudgeResult.clientSends, 0x00CE)
        assert(playerMove ~= nil, 'nudge dispatch should emit SetActorPosition')
        assert(math.abs(floatAt(playerMove.payload, 16) - 5) < 0.0001,
            'nudge dispatch should move the caller forward from rotation zero')

        local engageResult = player:engage(0x900002)
        assert(engageResult.succeeded,
            'nudgenpc target selection should succeed (error=' .. engageResult.errorName .. ')')
        local npcResult = player:sendChat('!nudgenpc 3 up')
        assert(npcResult.succeeded,
            'nudgenpc dispatch should succeed (error=' .. npcResult.errorName .. ')')
        local npcMove = findByOpcode(npcResult.clientSends, 0x00CF)
        assert(npcMove ~= nil, 'nudgenpc dispatch should emit MoveActorToPosition')
        assert(math.abs(floatAt(npcMove.payload, 12) - 33) < 0.0001,
            'nudgenpc dispatch should move the selected actor vertically')
    end)
end)
