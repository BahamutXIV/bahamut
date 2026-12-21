-----------------------------------
-- Spec: GM Death Commands
-- Covers !raise (in-place rescue) and !return (KO release to
-- homepoint) argument handling and handle calls with mocked players.
-----------------------------------

dofile('scripts/enum/message_type.lua')

local function newSandboxEnv(worldManager)
    local env = { getWorldManager = function() return worldManager end }
    for _, name in ipairs(
        {
            'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'string',
            'table', 'math', 'assert', 'setmetatable', 'getmetatable', 'unpack',
        }) do
        env[name] = _G[name]
    end

    env.bahamut                          = { messageType = bahamut.messageType }
    env._G                               = env
    local gmCommandsChunk, gmCommandsErr = loadfile('scripts/globals/gm_commands.lua')
    assert(gmCommandsChunk, 'failed to load gm commands: ' .. tostring(gmCommandsErr))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    return env
end

local function loadCommand(name, worldManager)
    local env = newSandboxEnv(worldManager or {})
    local chunk, err = loadfile('scripts/commands/gm/' .. name .. '.lua')
    assert(chunk, 'failed to load ' .. name .. ': ' .. tostring(err))
    setfenv(chunk, env)
    return chunk(), env
end

local function makePlayer(overrides)
    local calls = {}
    local player =
    {
        actorId = 0x100,
        actorName = 'Tester',
        isAlive = function(_self)
            return true
        end,
        isDead = function(_self)
            return false
        end,
        getID = function(_self)
            return 0x100
        end,
        getName = function(_self)
            return 'Tester'
        end,
        raise = function(_self)
            table.insert(calls, 'raise')
        end,
        returnHome = function(_self)
            table.insert(calls, 'returnHome')
        end,
        sendMessage = function(_self, _channel, _prefix, _text)
            table.insert(calls, 'message')
        end,
    }
    if overrides ~= nil then
        for key, value in pairs(overrides) do
            player[key] = value
        end
    end

    return player, calls
end

local function saw(calls, name)
    for i = 1, #calls do
        if calls[i] == name then
            return true
        end
    end

    return false
end

describe('GM raise command', function()
    it('raises the dead caller with no argument', function()
        local command = loadCommand('raise')
        local player, calls = makePlayer(
            {
                isDead = function(_self)
                    return true
                end,
            })

        command.onTrigger(player, nil)

        assert(saw(calls, 'raise'), '!raise should revive a dead caller')
    end)

    it('refuses a living caller', function()
        local command = loadCommand('raise')
        local player, calls = makePlayer()

        command.onTrigger(player, nil)

        assert(saw(calls, 'raise') == false, '!raise should not fire on the living')
        assert(saw(calls, 'message'), '!raise should explain the refusal')
    end)

    it('raises a named dead player through the world manager', function()
        local target, targetCalls = makePlayer(
            {
                isDead = function(_self)
                    return true
                end,
                getID = function(_self)
                    return 0x200
                end,
                getName = function(_self)
                    return 'Fallen'
                end,
            })
        local worldManager =
        {
            getPCInWorld = function(_self, name)
                if name == 'Fallen' then
                    return target
                end

                return nil
            end,
        }
        local command = loadCommand('raise', worldManager)
        local player, calls = makePlayer()

        command.onTrigger(player, 'Fallen')

        assert(saw(targetCalls, 'raise'), '!raise should revive the named dead player')
        assert(saw(calls, 'raise') == false, '!raise should not revive the caller')
        assert(saw(calls, 'message'), '!raise should confirm a remote rescue')
    end)

    it('errors on an unknown player name', function()
        local worldManager =
        {
            getPCInWorld = function(_self, _name)
                return nil
            end,
        }
        local command = loadCommand('raise', worldManager)
        local player, calls = makePlayer()

        command.onTrigger(player, 'Nobody')

        assert(saw(calls, 'message'), '!raise should report the missing player')
    end)
end)

describe('GM return command', function()
    it('releases a KO caller to its homepoint', function()
        local command = loadCommand('return')
        local player, calls = makePlayer(
            {
                isAlive = function(_self)
                    return false
                end,
            })

        command.onTrigger(player, nil)

        assert(saw(calls, 'returnHome'), '!return should release a KO caller')
        assert(saw(calls, 'message'), '!return should confirm the release')
    end)

    it('refuses a living caller', function()
        local command = loadCommand('return')
        local player, calls = makePlayer()

        command.onTrigger(player, nil)

        assert(saw(calls, 'returnHome') == false,
            '!return should not fire on the living')
    end)

    it('rejects arguments', function()
        local command = loadCommand('return')
        local player, calls = makePlayer(
            {
                isAlive = function(_self)
                    return false
                end,
            })

        command.onTrigger(player, 'Fallen')

        assert(saw(calls, 'returnHome') == false,
            '!return takes no target and should not fire with one')
    end)
end)
