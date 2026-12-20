-----------------------------------
-- Spec: Populace Linkshell Manager
-----------------------------------

describe('Populace linkshell manager', function()
    local function loadManager(env)
        env._G = env
        for _, name in ipairs({ 'type', 'tostring', 'pairs', 'ipairs', 'assert' }) do
            env[name] = _G[name]
        end

        local chunk, err = loadfile(
            'scripts/actor_templates/populace/PopulaceLinkshellManager.lua')
        assert(chunk, 'failed to load PopulaceLinkshellManager.lua: ' .. tostring(err))
        setfenv(chunk, env)
        return chunk()
    end

    -- Runs the create menu path with the world answering resultCode.
    local function runCreate(resultCode)
        local trace = { calls = {}, requests = {}, signals = {}, messages = {} }
        local env =
        {
            bahamut =
            {
                gameMessage = { NAME_ALREADY_USED = 25121 },
                messageType = { SYSTEM = 0x20 },
            },
            getWorldMaster = function() return 'worldMaster' end,
            getWorldManager = function()
                return
                {
                    requestWorldLinkshellCreate = function(_manager, player, name, crest)
                        trace.requests[#trace.requests + 1] = { player = player, name = name, crest = crest }
                    end,
                }
            end,
            waitForSignal = function(signal)
                trace.signals[#trace.signals + 1] = signal
                return resultCode
            end,
            callClientFunction = function(_player, name)
                trace.calls[#trace.calls + 1] = name
                -- Create command with the name and crest the player chose.
                if name == 'eventTalkStep2' then return 3, 'Bahamut', 4 end
            end,
        }
        local player =
        {
            sendGameMessage = function(_player, _target, _sender, textId)
                trace.messages[#trace.messages + 1] = textId
            end,
            endEvent = function() trace.ended = true end,
        }

        loadManager(env).onEventStarted(player, 'linkshellManager', 'talkDefault')
        trace.player = player
        return trace
    end

    -- Runs the disband menu path with the world answering resultCode.
    local function runDisband(resultCode)
        local trace = { calls = {}, requests = {}, signals = {}, messages = {} }
        local env =
        {
            bahamut =
            {
                gameMessage = { M25_LINKSHELL_HAS_BEEN_DISBANDED = 25126 },
                messageType = { SYSTEM = 0x20 },
            },
            getWorldMaster = function() return 'worldMaster' end,
            getWorldManager = function()
                return
                {
                    requestWorldLinkshellDisband = function(_manager, player, name)
                        trace.requests[#trace.requests + 1] = { player = player, name = name }
                    end,
                }
            end,
            waitForSignal = function(signal)
                trace.signals[#trace.signals + 1] = signal
                return resultCode
            end,
            callClientFunction = function(_player, name)
                trace.calls[#trace.calls + 1] = name
                -- Disband command for the shell the player chose.
                if name == 'eventTalkStep2' then return 5, 'Bahamut', 0 end
            end,
        }
        local player =
        {
            sendGameMessage = function(_player, _target, _sender, textId)
                trace.messages[#trace.messages + 1] = textId
            end,
            endEvent = function() trace.ended = true end,
        }

        loadManager(env).onEventStarted(player, 'linkshellManager', 'talkDefault')
        trace.player = player
        return trace
    end

    it('asks the world to disband the shell and waits on ls_result', function()
        local trace = runDisband(0)

        assert(#trace.requests == 1, 'disband should send one world request')
        assert(trace.requests[1].player == trace.player, 'request should carry the player')
        assert(trace.requests[1].name == 'Bahamut', 'request should carry the chosen name')
        assert(#trace.signals == 1 and trace.signals[1] == 'ls_result',
            'disband should park on the ls_result signal')
    end)

    it('confirms a disbanded shell and closes the menu', function()
        local trace = runDisband(0)

        assert(#trace.messages == 1 and trace.messages[1] == 25126,
            'result 0 should send the disbanded text')
        assert(trace.calls[#trace.calls] == 'eventTalkStepBreakDone',
            'result 0 should close the menu')
        assert(trace.ended, 'the event should end')
    end)

    it('closes the menu without the disbanded text when the world refuses', function()
        for _, resultCode in ipairs({ 1, 3 }) do
            local trace = runDisband(resultCode)

            assert(#trace.messages == 0, 'a refused disband should send no disbanded text')
            assert(trace.calls[#trace.calls] == 'eventTalkStepBreakDone',
                'a refused disband should close the menu')
            assert(trace.ended, 'the event should end')
        end
    end)

    it('asks the world to create the shell and waits on ls_result', function()
        local trace = runCreate(0)

        assert(#trace.requests == 1, 'create should send one world request')
        assert(trace.requests[1].player == trace.player, 'request should carry the player')
        assert(trace.requests[1].name == 'Bahamut', 'request should carry the chosen name')
        assert(trace.requests[1].crest == 4, 'request should carry the chosen crest')
        assert(#trace.signals == 1 and trace.signals[1] == 'ls_result',
            'create should park on the ls_result signal')
    end)

    it('confirms a created shell and ends the event', function()
        local trace = runCreate(0)

        assert(trace.calls[#trace.calls] == 'eventTalkStepMakeupDone',
            'result 0 should show the created confirmation')
        assert(#trace.messages == 0, 'result 0 should send no error text')
        assert(trace.ended, 'the event should end')
    end)

    it('reports a taken name and closes the menu', function()
        local trace = runCreate(1)

        assert(trace.messages[1] == 25121, 'result 1 should send the name-in-use text')
        assert(trace.calls[#trace.calls] == 'eventTalkStepBreakDone',
            'result 1 should close the menu')
        assert(trace.ended, 'the event should end')
    end)

    it('closes the menu on a generic failure', function()
        local trace = runCreate(3)

        assert(#trace.messages == 0, 'result 3 should send no name text')
        assert(trace.calls[#trace.calls] == 'eventTalkStepBreakDone',
            'result 3 should close the menu')
    end)
end)
