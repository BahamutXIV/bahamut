-----------------------------------
-- Spec: Eorzea Time and Weather
-----------------------------------

describe('Lua bindings for Eorzea time and zone weather formula', function()
    local eorzeaDayRealMs = 4200000
    local blockRealMs = 175 * 8 * 1000

    describe('bahamut.toEorzeaTime', function()
        it('returns midnight at epoch', function()
            local t = bahamut.toEorzeaTime(0)
            assert(t.hour == 0, 'epoch hour should be 0, got ' .. tostring(t.hour))
            assert(t.minute == 0, 'epoch minute should be 0, got ' .. tostring(t.minute))
            assert(t.second == 0, 'epoch second should be 0, got ' .. tostring(t.second))
        end)

        it('returns Eorzean 20:34:17 after one real hour', function()
            local t = bahamut.toEorzeaTime(3600000)
            assert(t.hour == 20,
                'one real hour should map to Eorzean hour 20, got ' .. tostring(t.hour))
            assert(t.minute == 34,
                'one real hour should map to Eorzean minute 34, got ' .. tostring(t.minute))
            assert(t.second == 17,
                'one real hour should map to Eorzean second 17, got ' .. tostring(t.second))
        end)

        it('is deterministic and day-invariant', function()
            local a = bahamut.toEorzeaTime(1234567)
            local b = bahamut.toEorzeaTime(1234567 + eorzeaDayRealMs)
            assert(a.hour == b.hour and a.minute == b.minute and a.second == b.second,
                'Eorzea time should repeat after one Eorzean day')
        end)
    end)

    describe('bahamut.eorzeanWeatherBlockIndex', function()
        it('advances when crossing the 8-Eorzean-hour boundary', function()
            local blockA = bahamut.eorzeanWeatherBlockIndex(0)
            local blockB = bahamut.eorzeanWeatherBlockIndex(blockRealMs)
            assert(blockA ~= blockB,
                'crossing a block boundary should change the block index, got '
                .. tostring(blockA) .. ' and ' .. tostring(blockB))
        end)

        it('is stable within a block', function()
            local blockA = bahamut.eorzeanWeatherBlockIndex(blockRealMs + 1)
            local blockB = bahamut.eorzeanWeatherBlockIndex(blockRealMs + 1000)
            assert(blockA == blockB,
                'block index should be stable within a block, got '
                .. tostring(blockA) .. ' and ' .. tostring(blockB))
        end)
    end)

    describe('bahamut.eorzeanWeatherTarget', function()
        it('hashes blockIndex 0 to target 0', function()
            assert(bahamut.eorzeanWeatherTarget(0) == 0,
                'XOR-shift hash of 0 should be 0')
        end)

        it('hashes blockIndex 1 to target 57', function()
            assert(bahamut.eorzeanWeatherTarget(1) == 57,
                'XOR-shift hash of 1 should be 57, got '
                .. tostring(bahamut.eorzeanWeatherTarget(1)))
        end)

        it('always returns a value in [0, 99]', function()
            for i = 0, 200 do
                local target = bahamut.eorzeanWeatherTarget(i)
                assert(target >= 0 and target <= 99,
                    'target should be in [0, 99], got ' .. tostring(target)
                    .. ' for blockIndex ' .. tostring(i))
            end
        end)
    end)

    describe('bahamut.pickWeatherForPool', function()
        local pool = { 8001, 8002, 8003, 8004 }

        it('picks pool[1] when target % size == 0', function()
            assert(bahamut.pickWeatherForPool(0, pool) == 8001,
                'target 0 mod 4 = 0, should pick pool[1] = 8001')
            assert(bahamut.pickWeatherForPool(4, pool) == 8001,
                'target 4 mod 4 = 0, should pick pool[1] = 8001')
        end)

        it('picks pool[4] when target % size == 3', function()
            assert(bahamut.pickWeatherForPool(3, pool) == 8004,
                'target 3 mod 4 = 3, should pick pool[4] = 8004')
            assert(bahamut.pickWeatherForPool(7, pool) == 8004,
                'target 7 mod 4 = 3, should pick pool[4] = 8004')
        end)
    end)

    describe('full formula composition', function()
        it('composes blockIndex -> target -> picked weatherId (dormant rotation helpers)', function()
            local pool = { 8001, 8002, 8003, 8004 }
            local block = bahamut.eorzeanWeatherBlockIndex(0)
            local target = bahamut.eorzeanWeatherTarget(block)
            local picked = bahamut.pickWeatherForPool(target, pool)
            local inPool = false
            for _, weatherId in ipairs(pool) do
                if weatherId == picked then
                    inPool = true
                    break
                end
            end

            assert(inPool,
                'picked weather should be from the pool, got ' .. tostring(picked))
        end)
    end)
end)
