-----------------------------------
-- Spec: GM Event Orchestration
-----------------------------------

local function newSandboxEnv()
    local env = {}
    for _, name in ipairs(
        {
            'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'string',
            'table', 'math', 'assert', 'setmetatable', 'getmetatable', 'unpack',
            'coroutine',
        }) do
        env[name] = _G[name]
    end

    -- Catalog chunks read enum tables at load; expose them through a fresh
    -- bahamut table so their own writes stay scoped to this sandbox.
    env.bahamut = { quest = bahamut.quest, zone = bahamut.zone, item = bahamut.item, messageType = bahamut.messageType, gameMessage = bahamut.gameMessage }
    env._G = env
    local messageTypes, messageTypeError = loadfile('scripts/enum/message_type.lua')
    assert(messageTypes, 'failed to load message types: ' .. tostring(messageTypeError))
    setfenv(messageTypes, env)
    messageTypes()
    local gmCommandsChunk, gmCommandsErr = loadfile('scripts/globals/gm_commands.lua')
    assert(gmCommandsChunk, 'failed to load gm commands: ' .. tostring(gmCommandsErr))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    return env
end

local function loadModules(commandName)
    local env = newSandboxEnv()
    local catalogChunk, catalogError = loadfile('scripts/data/instance_routes.lua')
    assert(catalogChunk, 'failed to load event catalog: ' .. tostring(catalogError))
    setfenv(catalogChunk, env)
    catalogChunk()

    env.kickEventContinue = function(player, actor, eventName, ...)
        player:kickEvent(actor, eventName, ...)
        return coroutine.yield('_WAIT_EVENT', player)
    end
    env.callClientFunction = function(player, functionName, ...)
        player:runEventFunction(functionName, ...)
        return coroutine.yield('_WAIT_EVENT', player)
    end

    local commandChunk, commandError =
        loadfile('scripts/commands/gm/' .. commandName .. '.lua')
    assert(commandChunk, 'failed to load ' .. commandName .. ': ' .. tostring(commandError))
    setfenv(commandChunk, env)
    return commandChunk(), env
end

local function makePlayer(options)
    options = options or {}
    local calls = {}
    local quest = options.quest
    local director =
    {
        actorId = 0x44D00001,
        startDirector = function(_self, ...)
            calls[#calls + 1] = { name = 'startDirector', args = { ... } }
        end,
    }
    local zone = options.zone
    if zone == nil and not options.missingZone then
        zone =
        {
            createDirector = function(_self, ...)
                calls[#calls + 1] = { name = 'createDirector', args = { ... } }
                if options.missingDirector then
                    return nil
                end

                return director
            end,
        }
    end

    local player =
    {
        actorId = 0x100,
        sendMessage = function(_self, ...)
            calls[#calls + 1] = { name = 'sendMessage', args = { ... } }
        end,
        getZoneId = function()
            return options.zoneId or 155
        end,
        getPrivateArea = function()
            if options.privateArea == false then
                return nil
            end

            return options.privateArea or
                {
                    name = 'PrivateAreaMasterPast',
                    type = 1,
                }
        end,
        getQuest = function(_self, questId)
            calls[#calls + 1] = { name = 'getQuest', args = { questId } }
            return quest
        end,
        getZone = function()
            return zone
        end,
        addDirector = function(_self, ...)
            calls[#calls + 1] = { name = 'addDirector', args = { ... } }
        end,
        kickEvent = function(_self, ...)
            calls[#calls + 1] = { name = 'kickEvent', args = { ... } }
        end,
        runEventFunction = function(_self, ...)
            calls[#calls + 1] = { name = 'runEventFunction', args = { ... } }
        end,
        endEvent = function(_self, ...)
            calls[#calls + 1] = { name = 'endEvent', args = { ... } }
        end,
    }
    return player, calls
end

local function makeQuest(phase)
    return
    {
        actorId = 0xA0F00000 + 110006,
        getPhase = function()
            return phase
        end,
    }
end

local function findCall(calls, name)
    for i = 1, #calls do
        if calls[i].name == name then
            return calls[i]
        end
    end

    return nil
end

local function countCalls(calls, name)
    local count = 0
    for i = 1, #calls do
        if calls[i].name == name then
            count = count + 1
        end
    end

    return count
end

local function findByOpcode(clientSends, opcode)
    for i = 1, #clientSends do
        if clientSends[i].opcode == opcode then
            return clientSends[i]
        end
    end

    return nil
end

local function uint32At(payload, offset)
    return payload[offset + 1]
        + payload[offset + 2] * 0x100
        + payload[offset + 3] * 0x10000
        + payload[offset + 4] * 0x1000000
end

local function payloadContains(payload, text)
    local bytes = {}
    for i = 1, #payload do
        bytes[i] = string.char(payload[i])
    end

    return table.concat(bytes):find(text, 1, true) ~= nil
end

local function findByOpcodeContaining(clientSends, opcode, text)
    for i = 1, #clientSends do
        if clientSends[i].opcode == opcode and payloadContains(clientSends[i].payload, text) then
            return clientSends[i]
        end
    end

    return nil
end

describe('GM cutscene orchestration command', function()
    it('rejects every cutscene catalog precondition before starting a director', function()
        local command = loadModules('cutscene')

        local unknown, unknownCalls = makePlayer()
        command.onTrigger(unknown, 'unknown')
        assert(findCall(unknownCalls, 'createDirector') == nil,
            'cutscene should reject an unknown catalog name')

        local wrongZone, wrongZoneCalls = makePlayer({ zoneId = 206 })
        command.onTrigger(wrongZone, 'man0g100')
        assert(findCall(wrongZoneCalls, 'createDirector') == nil,
            'cutscene should reject a zone mismatch')

        local wrongArea, wrongAreaCalls = makePlayer(
            {
                privateArea = { name = 'PrivateAreaMasterPast', type = 2 },
            })
        command.onTrigger(wrongArea, 'man0g100')
        assert(findCall(wrongAreaCalls, 'createDirector') == nil,
            'cutscene should reject a private-area mismatch')

        local missingQuest, missingQuestCalls = makePlayer()
        command.onTrigger(missingQuest, 'man0g100')
        assert(findCall(missingQuestCalls, 'createDirector') == nil,
            'cutscene should reject a missing owned quest')

        local wrongPhase, wrongPhaseCalls = makePlayer({ quest = makeQuest(5) })
        command.onTrigger(wrongPhase, 'man0g100')
        assert(findCall(wrongPhaseCalls, 'createDirector') == nil,
            'cutscene should reject a quest-phase mismatch')

        local missingZone, missingZoneCalls = makePlayer(
            {
                quest = makeQuest(0),
                missingZone = true,
            })
        command.onTrigger(missingZone, 'man0g100')
        assert(findCall(missingZoneCalls, 'createDirector') == nil,
            'cutscene should reject a missing active zone object')

        local missingDirector, missingDirectorCalls = makePlayer(
            {
                quest = makeQuest(0),
                missingDirector = true,
            })
        command.onTrigger(missingDirector, 'man0g100')
        assert(countCalls(missingDirectorCalls, 'createDirector') == 1,
            'cutscene should attempt the allowlisted director exactly once')
        assert(findCall(missingDirectorCalls, 'kickEvent') == nil,
            'cutscene should reject a failed director creation')
    end)

    it('waits for EventStart before delegating the cataloged client function', function()
        local command = loadModules('cutscene')
        local player, calls = makePlayer({ quest = makeQuest(0) })
        local thread = coroutine.create(function()
            command.onTrigger(player, 'man0g100')
        end)

        local ok, waitKind = coroutine.resume(thread)
        assert(ok and waitKind == '_WAIT_EVENT', 'cutscene should wait after its director kick')
        assert(findCall(calls, 'addDirector') ~= nil, 'cutscene should add its director')
        assert(findCall(calls, 'startDirector') ~= nil, 'cutscene should start its director')
        assert(findCall(calls, 'kickEvent') ~= nil, 'cutscene should kick the director event')
        assert(findCall(calls, 'runEventFunction') == nil,
            'cutscene must not delegate before EventStart')

        ok, waitKind = coroutine.resume(thread)
        assert(ok and waitKind == '_WAIT_EVENT', 'cutscene should wait for delegated EventUpdate')
        local delegate = findCall(calls, 'runEventFunction')
        assert(delegate ~= nil and delegate.args[1] == 'delegateEvent',
            'cutscene should use delegateEvent after EventStart')
        assert(delegate.args[4] == 'processEvent100',
            'cutscene should use the cataloged quest client function')
        assert(findCall(calls, 'endEvent') == nil,
            'cutscene should not end before the delegated event resumes')

        ok = coroutine.resume(thread)
        assert(ok and coroutine.status(thread) == 'dead',
            'cutscene should complete after the delegated event resumes')
        assert(findCall(calls, 'endEvent') ~= nil,
            'cutscene should end the completed event')
    end)

    it('routes cutscene handshakes through the real Lua host', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                sessionId = 0x100,
                gmLevel = 3,
                zoneId = 155,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 1,
                quests = { { id = 110006, phase = 0 } },
            })
        assert(player:login().succeeded, 'cutscene orchestration login should succeed')

        local cutsceneResult = player:sendChat('!cutscene man0g100')
        assert(cutsceneResult.succeeded, 'cutscene dispatch should start successfully')
        local directorKick = findByOpcode(cutsceneResult.clientSends, 0x012F)
        assert(directorKick ~= nil, 'cutscene should emit a director KickEvent')
        assert(payloadContains(directorKick.payload, 'noticeEvent'),
            'cutscene should start the allowlisted director event')
        local directorId = uint32At(directorKick.payload, 0x04)

        local startResult = player:startEvent(0x100, 'noticeEvent', 5, directorId)
        assert(startResult.succeeded, 'cutscene EventStart handshake should resume')
        local delegate = findByOpcodeContaining(startResult.clientSends, 0x0130, 'processEvent100')
        assert(delegate ~= nil, 'cutscene EventStart should emit the cataloged delegateEvent')
        assert(payloadContains(delegate.payload, 'delegateEvent'),
            'cutscene should call delegateEvent')

        local updateResult = player:updateEvent(directorId, 5)
        assert(updateResult.succeeded, 'cutscene EventUpdate handshake should resume')
        assert(findByOpcode(updateResult.clientSends, 0x0131) ~= nil,
            'cutscene should emit EndEvent after the delegated function')
    end)
end)
