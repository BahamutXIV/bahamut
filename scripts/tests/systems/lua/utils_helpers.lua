-----------------------------------
-- Spec: Utils Helpers
-----------------------------------

describe('utils helpers (scripts/utils/utils.lua)', function()
    setup(function()
        dofile('scripts/utils/utils.lua')
    end)

    it('utils table exists after loading the utils tier', function()
        assert(type(bahamut.utils) == 'table', 'bahamut.utils should be a table, got ' .. type(bahamut.utils))
        assert(type(bahamut.utils.isFinite) == 'function', 'bahamut.utils.isFinite should be a function')
        assert(type(bahamut.utils.horizontalDistance) == 'function', 'bahamut.utils.horizontalDistance should be a function')
        assert(type(bahamut.utils.hasLivePosition) == 'function', 'bahamut.utils.hasLivePosition should be a function')
    end)

    it('preserves finite-number and horizontal-distance semantics', function()
        assert(bahamut.utils.isFinite(0) and bahamut.utils.isFinite(-12.5), 'normal numbers should be finite')
        assert(not bahamut.utils.isFinite(math.huge), 'positive infinity should not be finite')
        assert(not bahamut.utils.isFinite(-math.huge), 'negative infinity should not be finite')
        assert(not bahamut.utils.isFinite(0 / 0), 'NaN should not be finite')
        assert(bahamut.utils.horizontalDistance(1, 2, 4, 6) == 5,
            'horizontalDistance should use the XZ plane')
    end)

    it('preserves the all-zero position sentinel', function()
        assert(bahamut.utils.hasLivePosition(nil) == nil, 'a missing actor should remain nil')
        assert(not bahamut.utils.hasLivePosition({ positionX = 0.000, positionY = 0.000, positionZ = 0.000 }),
            'an all-zero actor position should not be live')
        assert(bahamut.utils.hasLivePosition({ positionX = 0.000, positionY = 1.000, positionZ = 0.000 }),
            'a nonzero component should make the actor position live')
    end)
end)
