-----------------------------------
-- Spec: Zone Tick
-----------------------------------

-- Zone ticks remain wire-silent across weather-block boundaries.
describe('zone tick emits no periodic weather', function()
    local blockRealMs = 175 * 8 * 1000

    it('emits zero weather packets across an Eorzean block crossing', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(0x100)
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        player:installRegionWeatherPools(
            {
                -- Each scheduled region must still find its candidates in the replaced pools.
                { regionId = 101, weatherIds = { 8001, 8002, 8003, 8004, 8006, 8007 } },
                { regionId = 102, weatherIds = { 8002, 8003, 8004, 8006, 8007 } },
                { regionId = 103, weatherIds = { 8001, 8002, 8003, 8004, 8007, 8010 } },
                { regionId = 104, weatherIds = { 8001, 8002, 8003, 8004, 8007, 8012 } },
                { regionId = 105, weatherIds = { 8002, 8003, 8004, 8007, 8017 } },
            })

        -- Prove the ticks genuinely straddle an Eorzean weather block: a zero-packet assertion is vacuous if the advance never crossed one.
        local blockBefore = bahamut.eorzeanWeatherBlockIndex(0)
        local blockAfter = bahamut.eorzeanWeatherBlockIndex(blockRealMs + 1000)
        assert(blockBefore ~= blockAfter,
            'test clock advance must cross an Eorzean weather block boundary')

        local firstBlock = player:advanceWorldTick(blockRealMs + 1000)
        assert(firstBlock.succeeded,
            'first block tick should succeed (error=' .. firstBlock.errorName .. ')')
        assert(#firstBlock.clientSends == 0,
            'crossing a block boundary must emit zero wire packets (got '
            .. tostring(#firstBlock.clientSends) .. ')')

        local withinBlock = player:advanceWorldTick(1000)
        assert(withinBlock.succeeded,
            'within-block tick should succeed (error=' .. withinBlock.errorName .. ')')
        assert(#withinBlock.clientSends == 0,
            'within-block tick should emit zero wire packets (got '
            .. tostring(#withinBlock.clientSends) .. ')')

        local secondBlock = player:advanceWorldTick(blockRealMs)
        assert(secondBlock.succeeded,
            'second block tick should succeed (error=' .. secondBlock.errorName .. ')')
        assert(#secondBlock.clientSends == 0,
            'second block crossing must emit zero wire packets (got '
            .. tostring(#secondBlock.clientSends) .. ')')
    end)
end)
