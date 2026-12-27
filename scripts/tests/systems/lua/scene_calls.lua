-----------------------------------
-- Spec: Scene Calls
-----------------------------------

describe('client scene calls', function()
    local function run(name, cancelled, ...)
        local env = setmetatable({ bahamut = {} }, { __index = _G })
        local chunk = assert(loadfile('scripts/globals/events.lua'))
        setfenv(chunk, env)
        chunk()

        local player =
        {
            runEventFunction = function() end,
            isSceneCancelled = function() return cancelled end,
        }
        local thread = coroutine.create(function()
            local results = { env[name](player, 'probe') }
            return results, env.bahamut.sceneCancelled
        end)
        assert(coroutine.resume(thread))
        local ok, results, marker = coroutine.resume(thread, ...)
        assert(ok, results)
        return results, marker
    end

    it('passes a completed reply through unchanged', function()
        local results = run('callClientScene', false, 3, 4)
        assert(#results == 2 and results[1] == 3 and results[2] == 4)
    end)

    it('returns the cancelled result for a cancelled call', function()
        local results, marker = run('callClientScene', true)
        assert(marker ~= nil and #results == 1 and results[1] == marker)
    end)

    it('leaves callClientFunction returning nothing for a cancelled call', function()
        local results = run('callClientFunction', true)
        assert(#results == 0)
    end)
end)
