-----------------------------------
-- Spec: Interaction Variables
-----------------------------------

describe('interaction var helpers', function()
    setup(function()
        dofile('scripts/globals/interaction/vars.lua')
    end)

    local function makePlayer(seedVars, seedLocalVars)
        local vars = {}
        local localVars = {}
        for k, v in pairs(seedVars or {}) do
            vars[k] = v
        end

        for k, v in pairs(seedLocalVars or {}) do
            localVars[k] = v
        end

        local recorded = {}
        local player =
        {
            getCharVar = function(_self, name)
                return vars[name] or 0
            end,
            setCharVar = function(_self, name, value, expiry)
                recorded[#recorded + 1] =
                { fn = 'setCharVar', name = name, value = value, expiry = expiry }
                if value == 0 then
                    vars[name] = nil
                else
                    vars[name] = value
                end
            end,
            incrementCharVar = function(_self, name, delta)
                recorded[#recorded + 1] = { fn = 'incrementCharVar', name = name, delta = delta }
            end,
            setCharVarExpiration = function(_self, name, expiry)
                recorded[#recorded + 1] = { fn = 'setCharVarExpiration', name = name, expiry = expiry }
            end,
            clearVarsWithPrefix = function(_self, prefix)
                recorded[#recorded + 1] = { fn = 'clearVarsWithPrefix', prefix = prefix }
            end,
            getLocalVar = function(_self, name)
                return localVars[name] or 0
            end,
            setLocalVar = function(_self, name, value)
                recorded[#recorded + 1] = { fn = 'setLocalVar', name = name, value = value }
                localVars[name] = value
            end,
        }
        return player, recorded
    end

    local bases =
    {
        {
            name = 'Actor',
            newInstance = function() return Actor:new('Actor[1]') end,
        },
    }

    for _, baseInfo in ipairs(bases) do
        describe(baseInfo.name, function()
            local instance
            local prefix

            before_each(function()
                instance = baseInfo.newInstance()
                prefix = instance.varPrefix
            end)

            it('getCharVar returns a seeded value', function()
                local player = makePlayer({ [prefix .. 'Progress'] = 10 })
                assert(instance:getCharVar(player, 'Progress') == 10,
                    'getCharVar should read the seeded prefixed value')
            end)

            it('getCharVar returns 0 for a missing var', function()
                local player = makePlayer()
                assert(instance:getCharVar(player, 'Missing') == 0,
                    'getCharVar should return 0 for an unseeded var')
            end)

            it('setCharVar records a prefixed write', function()
                local player, recorded = makePlayer()
                instance:setCharVar(player, 'Foo', 5, 12345)
                assert(#recorded == 1, 'setCharVar should record exactly one call')
                assert(recorded[1].fn == 'setCharVar', 'recorded call should be setCharVar')
                assert(recorded[1].name == prefix .. 'Foo', 'name should be prefixed')
                assert(recorded[1].value == 5, 'value should pass through')
                assert(recorded[1].expiry == 12345, 'expiry should pass through')
            end)

            it('incrementCharVar records a prefixed delta', function()
                local player, recorded = makePlayer()
                instance:incrementCharVar(player, 'Count', 3)
                assert(#recorded == 1, 'incrementCharVar should record exactly one call')
                assert(recorded[1].fn == 'incrementCharVar', 'recorded call should be incrementCharVar')
                assert(recorded[1].name == prefix .. 'Count', 'name should be prefixed')
                assert(recorded[1].delta == 3, 'delta should pass through')
            end)

            it('setCharVarExpiration records a prefixed expiry', function()
                local player, recorded = makePlayer()
                instance:setCharVarExpiration(player, 'Foo', 5555)
                assert(#recorded == 1, 'setCharVarExpiration should record exactly one call')
                assert(recorded[1].fn == 'setCharVarExpiration',
                    'recorded call should be setCharVarExpiration')
                assert(recorded[1].name == prefix .. 'Foo', 'name should be prefixed')
                assert(recorded[1].expiry == 5555, 'expiry should pass through')
            end)

            it('cleanup clears vars under the instance prefix', function()
                local player, recorded = makePlayer()
                instance:cleanup(player)
                assert(#recorded == 1, 'cleanup should record exactly one call')
                assert(recorded[1].fn == 'clearVarsWithPrefix',
                    'recorded call should be clearVarsWithPrefix')
                assert(recorded[1].prefix == prefix, 'prefix should be the instance varPrefix')
            end)

            it('cleanup is a no-op with a nil player', function()
                assert(pcall(function() instance:cleanup(nil) end),
                    'cleanup should not error with a nil player')
            end)

            it('getLocalVar / setLocalVar are prefixed like getCharVar / setCharVar', function()
                local player = makePlayer(nil, { [prefix .. 'Seen'] = 7 })
                assert(instance:getLocalVar(player, 'Seen') == 7,
                    'getLocalVar should read the seeded prefixed local var')
                assert(instance:getLocalVar(player, 'Unseen') == 0,
                    'getLocalVar should return 0 for an unseeded local var')

                local recorded
                player, recorded = makePlayer()
                instance:setLocalVar(player, 'Bar', 7)
                assert(#recorded == 1, 'setLocalVar should record exactly one call')
                assert(recorded[1].fn == 'setLocalVar', 'recorded call should be setLocalVar')
                assert(recorded[1].name == prefix .. 'Bar', 'name should be prefixed')
                assert(recorded[1].value == 7, 'value should pass through')
            end)
        end)
    end
end)
