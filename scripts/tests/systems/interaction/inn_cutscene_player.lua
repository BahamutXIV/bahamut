-----------------------------------
-- Spec: Inn Cutscene Player
-----------------------------------

describe('inn cutscene replay conversation', function()
    local function startTalk()
        local calls = { requests = {}, ended = 0 }
        local env = setmetatable({ bahamut = {} }, { __index = _G })
        local events = assert(loadfile('scripts/globals/events.lua'))
        setfenv(events, env)
        events()
        local script = assert(loadfile('scripts/actor_templates/populace/PopulaceCutscenePlayer.lua'))
        setfenv(script, env)
        local player =
        {
            runEventFunction = function(_self, name, ...)
                calls.requests[#calls.requests + 1] = { name = name, count = select('#', ...) }
            end,
            endEvent = function() calls.ended = calls.ended + 1 end,
        }
        local talk = coroutine.create(function()
            script().onEventStarted(player, {}, 'talkDefault')
        end)
        local ok, wait, receiver = coroutine.resume(talk)
        assert(ok and wait == '_WAIT_EVENT' and receiver == player,
            'the conversation must wait for its client callback')
        assert(#calls.requests == 1 and calls.requests[1].name == 'processClientTalkEvent',
            'the retail conversation must own the replay menu and playback')
        assert(calls.requests[1].count == 0, 'the server must not supply an inferred replay tuple')
        assert(calls.ended == 0 and coroutine.status(talk) == 'suspended',
            'the event must remain open during client selection and playback')
        return talk, calls
    end

    it('closes the event once after the client finishes its replay loop', function()
        local talk, calls = startTalk()
        assert(calls.ended == 0, 'playback must finish before the server closes the event')
        assert(coroutine.resume(talk))
        assert(coroutine.status(talk) == 'dead' and calls.ended == 1)
        assert(#calls.requests == 1, 'the client handles its selector and replay loop')
    end)

    it('closes a cancelled conversation without a server replay', function()
        local talk, calls = startTalk()
        assert(coroutine.resume(talk, false, 0))
        assert(coroutine.status(talk) == 'dead' and calls.ended == 1)
        assert(#calls.requests == 1, 'cancellation must not start a server replay')
    end)
end)
