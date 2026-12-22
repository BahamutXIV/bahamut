-----------------------------------
-- Spec: Vengeance Effect Script
-----------------------------------

local function recorder()
    local calls = {}
    local requests = {}
    for _, name in ipairs({ 'setAmount', 'requestCounter' }) do
        requests[name] = function(value)
            calls[#calls + 1] = { name = name, value = value }
        end
    end

    return requests, calls
end

describe('vengeance effect', function()
    local effect

    before_each(function()
        local chunk, err = loadfile('scripts/effects/vengeance.lua')
        assert(chunk, 'failed to load effects/vengeance.lua: ' .. tostring(err))
        effect = chunk()
    end)

    it('defines only the damage-taken hook', function()
        assert(type(effect.onDamageTaken) == 'function')
        for _, hook in ipairs({ 'onGain', 'onLose', 'onTick' }) do
            assert(effect[hook] == nil, 'effects/vengeance.lua should not define ' .. hook)
        end
    end)

    it('halves a physical hit and counters the halved amount plus one', function()
        local requests, calls = recorder()
        effect.onDamageTaken({ tier = 1 }, { amount = 101, physical = true, retaliates = true }, requests)
        assert(#calls == 2)
        assert(calls[1].name == 'setAmount' and calls[1].value == 50)
        assert(calls[2].name == 'requestCounter' and calls[2].value == 51)
    end)

    it('never halves below one', function()
        local requests, calls = recorder()
        effect.onDamageTaken({ tier = 1 }, { amount = 1, physical = true, retaliates = true }, requests)
        assert(calls[1].value == 1 and calls[2].value == 2)
    end)

    it('reacts to a spell only at tier 2', function()
        local requests, calls = recorder()
        effect.onDamageTaken({ tier = 1 }, { amount = 100, physical = false, retaliates = true }, requests)
        assert(#calls == 0)
        effect.onDamageTaken({ tier = 2 }, { amount = 100, physical = false, retaliates = true }, requests)
        assert(#calls == 2 and calls[1].value == 50 and calls[2].value == 51)
    end)

    it('does nothing when the hit cannot be countered', function()
        local requests, calls = recorder()
        effect.onDamageTaken({ tier = 2 }, { amount = 100, physical = true, retaliates = false }, requests)
        assert(#calls == 0)
    end)
end)
