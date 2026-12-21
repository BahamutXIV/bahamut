-----------------------------------
-- Spec: GM Moderation Commands
-----------------------------------

dofile('scripts/enum/message_type.lua')

local function sandbox()
    local env = {}
    for _, name in ipairs({ 'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next', 'math', 'string', 'table', 'assert' }) do
        env[name] = _G[name]
    end

    -- Real message-channel vocabulary; converted commands read it at run time.
    env.bahamut                          = { messageType = bahamut.messageType, gameMessage = bahamut.gameMessage }
    env._G                               = env
    local gmCommandsChunk, gmCommandsErr = loadfile('scripts/globals/gm_commands.lua')
    assert(gmCommandsChunk, 'failed to load gm commands: ' .. tostring(gmCommandsErr))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    return env
end

describe('moderation GM commands', function()
    it('resolves a named jail target and routes the world action', function()
        local calls = {}
        local messages = {}
        local target = { actorId = 200, getName = function() return 'Multi Word' end }
        local env = sandbox()
        env.getWorldManager = function()
            return
            {
                getPCInWorld = function(_, name) return name == 'Multi Word' and target or nil end,
                jailPlayer = function(_, actor) calls[#calls + 1] = actor end,
            }
        end
        local chunk = assert(loadfile('scripts/commands/gm/jail.lua'))
        setfenv(chunk, env)
        local command = chunk()
        command.onTrigger(
            { sendMessage = function(_self, _type, _sender, message) messages[#messages + 1] = message end },
            'Multi Word')
        assert(#calls == 1 and calls[1] == target)
        assert(messages[1] == 'Requested jail for Multi Word.', tostring(messages[1]))
    end)

    it('resolves pardon and rejects missing moderation targets', function()
        local calls = {}
        local messages = {}
        local target = { actorId = 200, getName = function() return 'Multi Word' end }
        local env = sandbox()
        env.getWorldManager = function()
            return
            {
                getPCInWorld = function(_, name) return name == 'Multi Word' and target or nil end,
                jailPlayer = function(_, actor) calls[#calls + 1] = { 'jail', actor } end,
                pardonPlayer = function(_, actor) calls[#calls + 1] = { 'pardon', actor } end,
                toggleImmortal = function(_, actor) calls[#calls + 1] = { 'immortal', actor } end,
            }
        end
        local player = { sendMessage = function(_, _, _, message) messages[#messages + 1] = message end }
        for _, case in ipairs(
            {
                { 'jail',     nil },
                { 'jail',     'Missing Player' },
                { 'pardon',   nil },
                { 'pardon',   'Missing Player' },
                { 'immortal', 'Missing Player' },
            }) do
            local chunk = assert(loadfile('scripts/commands/gm/' .. case[1] .. '.lua'))
            setfenv(chunk, env)
            chunk().onTrigger(player, case[2])
        end

        local pardon = assert(loadfile('scripts/commands/gm/pardon.lua'))
        setfenv(pardon, env)
        pardon().onTrigger(player, 'Multi Word')
        assert(#calls == 1 and calls[1][1] == 'pardon' and calls[1][2] == target)
        assert(#messages == 11, 'each rejected command should emit an error and usage, then pardon reports')
        assert(messages[11] == 'Requested pardon for Multi Word.', tostring(messages[11]))
    end)

    it('parses a multiword target with a final level token', function()
        local calls = {}
        local messages = {}
        local target = { actorId = 200, getName = function() return 'Multi Word' end }
        local env = sandbox()
        env.getWorldManager = function()
            return
            {
                getPCInWorld = function(_, name) return name == 'Multi Word' and target or nil end,
                setPlayerLevel = function(_, actor, level) calls[#calls + 1] = { actor, level } end,
            }
        end
        local chunk = assert(loadfile('scripts/commands/gm/setplayerlevel.lua'))
        setfenv(chunk, env)
        local command = chunk()
        command.onTrigger(
            { sendMessage = function(_self, _type, _sender, message) messages[#messages + 1] = message end },
            'Multi Word 42')
        assert(#calls == 1 and calls[1][1] == target and calls[1][2] == 42)
        assert(messages[1] == "Requested Multi Word's level set to 42.", tostring(messages[1]))
    end)

    it('uses the caller for lone level and immortal toggles', function()
        local calls = {}
        local env = sandbox()
        env.getWorldManager = function()
            return
            {
                setPlayerLevel = function(_, actor, level) calls[#calls + 1] = { actor, level } end,
                toggleImmortal = function(_, actor) calls[#calls + 1] = { actor, 'immortal' } end,
            }
        end
        local chunk = assert(loadfile('scripts/commands/gm/setplayerlevel.lua'))
        setfenv(chunk, env)
        local command = chunk()
        local player =
        {
            getCursorTarget = function() return nil end,
            getName = function() return 'Calling Player' end,
            sendMessage = function() end,
        }
        command.onTrigger(player, '7')
        local immortal = assert(loadfile('scripts/commands/gm/immortal.lua'))
        setfenv(immortal, env)
        immortal().onTrigger(player)
        assert(calls[1][1] == player and calls[1][2] == 7)
        assert(calls[2][1] == player and calls[2][2] == 'immortal')
    end)

    it('uses the selected player for a bare immortal toggle', function()
        local calls = {}
        local target =
        {
            className = 'Player',
            getName = function() return 'Selected Player' end,
        }
        local messages = {}
        local env = sandbox()
        env.getWorldManager = function()
            return
            {
                toggleImmortal = function(_, actor) calls[#calls + 1] = actor end,
            }
        end
        local chunk = assert(loadfile('scripts/commands/gm/immortal.lua'))
        setfenv(chunk, env)
        chunk().onTrigger(
            {
                getCursorTarget = function() return target end,
                sendMessage = function(_self, _type, _sender, message)
                    messages[#messages + 1] = message
                end,
            })

        assert(#calls == 1 and calls[1] == target,
            'bare immortal should prefer the selected player')
        assert(#messages == 0,
            'native toggle action should own the state-aware confirmation')
    end)

    it('rejects invalid levels and missing named targets', function()
        local calls = {}
        local env = sandbox()
        env.getWorldManager = function()
            return
            {
                getPCInWorld = function() return nil end,
                setPlayerLevel = function(_, actor, level) calls[#calls + 1] = { actor, level } end,
            }
        end
        local chunk = assert(loadfile('scripts/commands/gm/setplayerlevel.lua'))
        setfenv(chunk, env)
        local command = chunk()
        local player = { sendMessage = function() end }
        for _, argument in ipairs({ '0', '51', '1.5', 'Missing Player 10' }) do
            command.onTrigger(player, argument)
        end

        assert(#calls == 0, 'invalid levels and missing targets must not mutate state')
    end)
end)
