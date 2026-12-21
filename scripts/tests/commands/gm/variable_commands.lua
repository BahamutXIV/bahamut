-----------------------------------
-- Spec: GM Variable Commands
-----------------------------------

dofile('scripts/enum/message_type.lua')

-- players maps a name to the world-player handle getPCInWorld returns.
local function loadCommand(name, players)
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
    env.bahamut           = { messageType = bahamut.messageType }
    env.getWorldManager   = function()
        return { getPCInWorld = function(_self, playerName) return (players or {})[playerName] end }
    end

    local gmCommandsChunk = assert(loadfile('scripts/globals/gm_commands.lua'))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    local chunk = assert(loadfile('scripts/commands/gm/' .. name .. '.lua'))
    setfenv(chunk, env)
    return chunk(), env
end

local function clear(list)
    for key in pairs(list) do
        list[key] = nil
    end
end

-- A player whose setters record every call.
local function makePlayer(name, actorId)
    local calls = {}
    local player =
    {
        actorId = actorId,
        getName = function() return name end,
        setCharVar = function(_self, varName, value) table.insert(calls, { 'setCharVar', varName, value }) end,
        setLocalVar = function(_self, varName, value) table.insert(calls, { 'setLocalVar', varName, value }) end,
    }
    return player, calls
end

-- A caller with id 1 whose setters record every call, and a selected target
-- that records its own calls, which a write must never reach.
local function makeCaller()
    local messages = {}
    local caller, calls = makePlayer('Caller', 1)
    caller.sendMessage = function(_self, messageType, sender, message)
        table.insert(messages, { messageType, sender, message })
    end

    local cursorTarget, cursorCalls = makePlayer('Selected', 2)
    caller.getCursorTarget = function() return cursorTarget end
    return caller, messages, calls, cursorCalls
end

local function assertUsageError(messages, text)
    assert(#messages == 2, 'a usage error should send the sentence and the usage line')
    assert(messages[1][1] == bahamut.messageType.SYSTEM_ERROR, 'usage errors use the error channel')
    assert(messages[1][3]:find(text, 1, true) ~= nil, 'usage sentence mismatch: ' .. messages[1][3])
    assert(messages[2][3]:find('Usage: !', 1, true) == 1, 'usage line missing')
end

describe('GM variable commands', function()
    describe('setvar', function()
        it('requests a character variable change on the caller', function()
            local setvar = loadCommand('setvar')
            local caller, messages, calls = makeCaller()

            setvar.onTrigger(caller, 'testVar -12')

            assert(#calls == 1 and calls[1][1] == 'setCharVar' and calls[1][2] == 'testVar' and calls[1][3] == -12,
                'setvar should pass the name and integer value to setCharVar')
            assert(messages[1][1] == bahamut.messageType.SYSTEM, 'the result uses the system channel')
            assert(messages[1][3] == "Requested character variable 'testVar' = -12 for Caller.",
                'setvar result mismatch: ' .. messages[1][3])
        end)

        it('accepts the int32 limits', function()
            local setvar = loadCommand('setvar')
            local caller, _messages, calls = makeCaller()

            setvar.onTrigger(caller, 'high 2147483647')
            setvar.onTrigger(caller, 'low -2147483648')

            assert(#calls == 2 and calls[1][3] == 2147483647 and calls[2][3] == -2147483648,
                'both int32 limits should be accepted')
        end)

        it('refuses a value that is not an int32', function()
            local setvar = loadCommand('setvar')
            local caller, messages, calls = makeCaller()

            setvar.onTrigger(caller, 'testVar')
            assertUsageError(messages, 'A variable name and a value are required.')
            for _, bad in ipairs({ 'abc', '1.5', '2147483648', '-2147483649', '0x10' }) do
                clear(messages)
                setvar.onTrigger(caller, 'testVar ' .. bad)
                assertUsageError(messages, 'Value must be a whole number')
            end

            assert(#calls == 0, 'a refused value should not reach setCharVar')
        end)

        it('refuses a missing name or value', function()
            local setvar = loadCommand('setvar')
            local caller, messages, calls = makeCaller()

            setvar.onTrigger(caller, '')
            assertUsageError(messages, 'A variable name and a value are required.')
            assert(messages[2][3] == 'Usage: !setvar <name> <value> [player]', 'usage line mismatch')
            assert(#calls == 0, 'refused input should not reach setCharVar')
        end)

        it('requests the change on the named player and never the caller or the selected target', function()
            local target, targetCalls = makePlayer('Limsa Test', 7)
            local setvar = loadCommand('setvar', { ['Limsa Test'] = target })
            local caller, messages, calls, cursorCalls = makeCaller()

            setvar.onTrigger(caller, 'testVar 5 Limsa Test')

            assert(#targetCalls == 1 and targetCalls[1][1] == 'setCharVar' and targetCalls[1][2] == 'testVar' and
                targetCalls[1][3] == 5, 'the named player should receive the write')
            assert(#calls == 0 and #cursorCalls == 0, 'the caller and selected target should not be written')
            assert(messages[1][1] == bahamut.messageType.SYSTEM and
                messages[1][3] == "Requested character variable 'testVar' = 5 for Limsa Test.",
                'named setvar result mismatch: ' .. messages[1][3])
        end)

        it('writes the caller, not the selected target, when no player is named', function()
            local setvar = loadCommand('setvar')
            local caller, _messages, calls, cursorCalls = makeCaller()

            setvar.onTrigger(caller, 'testVar 5')

            assert(#calls == 1 and #cursorCalls == 0, 'a write without a name should act on the caller only')
        end)

        it('refuses an unknown player as a state refusal without a write', function()
            local setvar = loadCommand('setvar')
            local caller, messages, calls, cursorCalls = makeCaller()

            setvar.onTrigger(caller, 'testVar 5 Nobody Here')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Nobody Here is not on this map process.',
                'an unknown player should be refused on the map process text')
            assert(#calls == 0 and #cursorCalls == 0, 'a refused player should not be written')
        end)

        it('refuses a quest variable name and points at the quest command', function()
            local setvar = loadCommand('setvar')
            local caller, messages, calls = makeCaller()

            setvar.onTrigger(caller, 'Quest[110005]Prog 3')
            setvar.onTrigger(caller, 'quest[110005]Prog 3')

            assert(#messages == 2 and messages[2][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3]:find('!quest set', 1, true) ~= nil,
                'a Quest[ name should be refused with a pointer to the quest command')
            assert(#calls == 0, 'a refused name should not reach setCharVar')
        end)

        it('refuses a quest variable name for another player', function()
            local target, targetCalls = makePlayer('Limsa Test', 7)
            local setvar = loadCommand('setvar', { ['Limsa Test'] = target })
            local caller, messages, calls = makeCaller()

            setvar.onTrigger(caller, 'Quest[110005]Prog 3 Limsa Test')
            setvar.onTrigger(caller, 'Quest[110005]Prog 3 Nobody')

            assert(#messages == 2 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3]:find('!quest set', 1, true) ~= nil and
                messages[2][3]:find('!quest set', 1, true) ~= nil,
                'a Quest[ name should be refused for every target, before the player is resolved')
            assert(#targetCalls == 0 and #calls == 0, 'a refused name should not reach any player')
        end)
    end)

    describe('setlocalvar', function()
        it('requests a local variable change on the caller', function()
            local setlocalvar = loadCommand('setlocalvar')
            local caller, messages, calls = makeCaller()

            setlocalvar.onTrigger(caller, 'phaseLatch 4294967295')
            setlocalvar.onTrigger(caller, 'zeroed 0')

            assert(#calls == 2 and calls[1][1] == 'setLocalVar' and calls[1][2] == 'phaseLatch' and
                calls[1][3] == 4294967295 and calls[2][2] == 'zeroed' and calls[2][3] == 0,
                'setlocalvar should pass both unsigned limits to setLocalVar')
            assert(messages[1][1] == bahamut.messageType.SYSTEM, 'the result uses the system channel')
            assert(messages[1][3] == "Requested local variable 'phaseLatch' = 4294967295 for Caller.",
                'setlocalvar result mismatch: ' .. messages[1][3])
        end)

        it('refuses a value outside unsigned 32-bit', function()
            local setlocalvar = loadCommand('setlocalvar')
            local caller, messages, calls = makeCaller()

            setlocalvar.onTrigger(caller, 'latch')
            assertUsageError(messages, 'A local variable name and a value are required.')
            for _, bad in ipairs({ '-1', '4294967296', '1.5', 'abc' }) do
                clear(messages)
                setlocalvar.onTrigger(caller, 'latch ' .. bad)
                assertUsageError(messages, 'Value must be a whole number from 0 to 4294967295')
            end

            assert(#calls == 0, 'a refused value should not reach setLocalVar')
        end)

        it('requests the change on the named player and never the caller or the selected target', function()
            local target, targetCalls = makePlayer('Limsa Test', 7)
            local setlocalvar = loadCommand('setlocalvar', { ['Limsa Test'] = target })
            local caller, messages, calls, cursorCalls = makeCaller()

            setlocalvar.onTrigger(caller, 'latch 5 Limsa Test')

            assert(#targetCalls == 1 and targetCalls[1][1] == 'setLocalVar' and targetCalls[1][2] == 'latch' and
                targetCalls[1][3] == 5, 'the named player should receive the write')
            assert(#calls == 0 and #cursorCalls == 0, 'the caller and selected target should not be written')
            assert(messages[1][3] == "Requested local variable 'latch' = 5 for Limsa Test.",
                'named setlocalvar result mismatch: ' .. messages[1][3])
        end)

        it('writes the caller, not the selected target, when no player is named', function()
            local setlocalvar = loadCommand('setlocalvar')
            local caller, _messages, calls, cursorCalls = makeCaller()

            setlocalvar.onTrigger(caller, 'latch 5')

            assert(#calls == 1 and #cursorCalls == 0, 'a write without a name should act on the caller only')
        end)

        it('refuses an unknown player as a state refusal without a write', function()
            local setlocalvar = loadCommand('setlocalvar')
            local caller, messages, calls, cursorCalls = makeCaller()

            setlocalvar.onTrigger(caller, 'latch 5 Nobody Here')

            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR and
                messages[1][3] == 'Nobody Here is not on this map process.',
                'an unknown player should be refused on the map process text')
            assert(#calls == 0 and #cursorCalls == 0, 'a refused player should not be written')
        end)
    end)
end)
