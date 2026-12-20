-----------------------------------
-- Spec: Trail follower
-----------------------------------

describe('bahamut.trail (scripts/globals/trail.lua)', function()
    dofile('scripts/utils/utils.lua')
    dofile('scripts/globals/trail.lua')

    local epsilon = 0.001

    local function near(actual, expected, label)
        assert(type(actual) == 'number' and math.abs(actual - expected) <= epsilon,
            label .. ': expected ' .. tostring(expected) .. ', got ' .. tostring(actual))
    end

    local function nearPoint(x, y, z, expected, label)
        near(x, expected[1], label .. ' x')
        near(y, expected[2], label .. ' y')
        near(z, expected[3], label .. ' z')
    end

    -- y rises 10 over the first 10 yalms north; C-D is zero-length.
    local function corners()
        return
        {
            { x = 0.0,  y = 0.0,  z = 0.0 },
            { x = 0.0,  y = 10.0, z = 10.0 },
            { x = 10.0, y = 10.0, z = 10.0 },
            { x = 10.0, y = 10.0, z = 10.0 },
            { x = 10.0, y = 0.0,  z = 20.0 },
        }
    end

    -- 30 yalms out, 30 back along the same line, then a 10-yalm spur.
    local function outAndBack()
        return bahamut.trail.new(
            {
                { x = 0.0, y = 0.0, z = 0.0 },
                { x = 0.0, y = 0.0, z = 30.0 },
                { x = 0.0, y = 0.0, z = 0.0 },
                { x = 0.0, y = 0.0, z = -10.0 },
            })
    end

    it('new measures horizontal length and rejects a one-corner trail', function()
        local follower = bahamut.trail.new(corners())
        near(follower.length, 30.0, 'length')
        local expected = { 0.0, 10.0, 20.0, 20.0, 30.0 }
        assert(#follower.distances == #expected, 'one distance per corner')
        for index, distance in ipairs(expected) do
            near(follower.distances[index], distance, 'distance ' .. index)
        end

        near(follower.cursor, 0.0, 'cursor')
        assert(not pcall(bahamut.trail.new, { { x = 0.0, y = 0.0, z = 0.0 } }), 'a one-corner trail must fail')
        assert(not pcall(bahamut.trail.new, { { x = 0.0, y = 0.0, z = 0.0 }, { x = 1.0, z = 1.0 } }),
            'a corner without y must fail')
    end)

    it('pointAt interpolates y by horizontal fraction', function()
        local follower = bahamut.trail.new(corners())
        local x, y, z = bahamut.trail.pointAt(follower, 5.0)
        nearPoint(x, y, z, { 0.0, 5.0, 5.0 }, 'pointAt 5')
        x, y, z = bahamut.trail.pointAt(follower, 15.0)
        nearPoint(x, y, z, { 5.0, 10.0, 10.0 }, 'pointAt 15')
        x, y, z = bahamut.trail.pointAt(follower, 25.0)
        nearPoint(x, y, z, { 10.0, 5.0, 15.0 }, 'pointAt 25')
        x, y, z = bahamut.trail.pointAt(follower, 99.0)
        nearPoint(x, y, z, { 10.0, 0.0, 20.0 }, 'pointAt past the end')
    end)

    it('pointAt faces along the segment', function()
        local follower = bahamut.trail.new(corners())
        local _, _, _, north = bahamut.trail.pointAt(follower, 5.0)
        local _, _, _, east = bahamut.trail.pointAt(follower, 15.0)
        local _, _, _, northTo = bahamut.trail.pointAt(follower, 25.0)
        near(north, 0.0, 'north facing')
        near(east, math.pi / 2, 'east facing')
        near(northTo, 0.0, 'last segment facing')
    end)

    it('pointAt keeps a real facing on a leading zero-length segment', function()
        local follower = bahamut.trail.new(
            {
                { x = 0.0,  y = 0.0, z = 0.0 },
                { x = 0.0,  y = 0.0, z = 0.0 },
                { x = 10.0, y = 0.0, z = 0.0 },
            })
        local x, y, z, rotation = bahamut.trail.pointAt(follower, 0.0)
        nearPoint(x, y, z, { 0.0, 0.0, 0.0 }, 'pointAt 0')
        near(rotation, math.pi / 2, 'facing of the first real segment')
    end)

    it('advance steps the cursor, crosses corners and stops at the limit', function()
        local follower = bahamut.trail.new(corners())
        local x, y, z, rotation, finished = bahamut.trail.advance(follower, 6.0)
        nearPoint(x, y, z, { 0.0, 6.0, 6.0 }, 'first step')
        near(rotation, 0.0, 'first step facing')
        assert(finished == false, 'first step is not finished')
        near(follower.cursor, 6.0, 'cursor after the first step')

        x, y, z, rotation, finished = bahamut.trail.advance(follower, 6.0)
        nearPoint(x, y, z, { 2.0, 10.0, 10.0 }, 'second step')
        near(rotation, math.pi / 2, 'second step facing')
        assert(finished == false, 'second step is not finished')
        near(follower.cursor, 12.0, 'cursor after the second step')

        x, y, z, rotation, finished = bahamut.trail.advance(follower, 100.0, 25.0)
        near(follower.cursor, 25.0, 'cursor clamps to the limit')
        nearPoint(x, y, z, { 10.0, 5.0, 15.0 }, 'point at the limit')
        assert(finished == true, 'reaching the limit finishes')

        bahamut.trail.advance(follower, 5.0, 25.0)
        near(follower.cursor, 25.0, 'cursor holds at the limit')
        local _, _, _, _, again = bahamut.trail.advance(follower, 5.0, 25.0)
        assert(again == true, 'a cursor at the limit stays finished')

        local _, _, _, _, ended = bahamut.trail.advance(follower, 100.0)
        near(follower.cursor, 30.0, 'the limit defaults to the trail length')
        assert(ended == true, 'the trail end finishes')
    end)

    it('advance never moves back and treats a negative step as zero', function()
        local follower = bahamut.trail.new(corners())
        follower.cursor = 12.0
        bahamut.trail.advance(follower, -5.0)
        near(follower.cursor, 12.0, 'a negative step')

        local x, y, z, _, finished = bahamut.trail.advance(follower, 0.0)
        near(follower.cursor, 12.0, 'a zero step')
        nearPoint(x, y, z, { 2.0, 10.0, 10.0 }, 'a zero step returns the current point')
        assert(finished == false, 'a zero step short of the end is not finished')

        bahamut.trail.advance(follower, 5.0, 8.0)
        near(follower.cursor, 12.0, 'a limit behind the cursor never moves it back')
    end)

    it('project finds the nearest along-distance within a window', function()
        local follower = bahamut.trail.new(corners())
        local along, offset = bahamut.trail.project(follower, 1.0, 4.0)
        near(along, 4.0, 'along beside the first segment')
        near(offset, 1.0, 'offset beside the first segment')

        along, offset = bahamut.trail.project(follower, 12.0, 10.0)
        near(along, 20.0, 'along past corner C')
        near(offset, 2.0, 'offset past corner C')

        along, offset = bahamut.trail.project(follower, 10.0, 30.0)
        near(along, 30.0, 'along past the end')
        near(offset, 10.0, 'offset past the end')
    end)

    it('project honors the window on an out-and-back trail', function()
        local follower = outAndBack()
        local along, offset = bahamut.trail.project(follower, 1.0, 10.0)
        near(along, 10.0, 'the first segment wins a tie with no preference')
        near(offset, 1.0, 'tie offset')

        along = bahamut.trail.project(follower, 1.0, 10.0, 35.0, 70.0)
        near(along, 50.0, 'a window past the outbound leg')

        along = bahamut.trail.project(follower, 1.0, 10.0, 0.0, 25.0)
        near(along, 10.0, 'a window before the inbound leg')

        along = bahamut.trail.project(follower, 1.0, 10.0, 50.0, 20.0)
        near(along, 20.0, 'an inverted window collapses to its end')
    end)

    it('project breaks a near-tie toward the preferred distance', function()
        local follower = outAndBack()
        near(bahamut.trail.project(follower, 1.0, 10.0, 0.0, 70.0, 45.0), 50.0, 'preferring the inbound leg')
        near(bahamut.trail.project(follower, 1.0, 10.0, 0.0, 70.0, 12.0), 10.0, 'preferring the outbound leg')

        -- The inbound leg runs 2 yalms east, so the outbound reading is nearer by more than the tolerance.
        local offsetLegs = bahamut.trail.new(
            {
                { x = 0.0, y = 0.0, z = 0.0 },
                { x = 0.0, y = 0.0, z = 30.0 },
                { x = 2.0, y = 0.0, z = 30.0 },
                { x = 2.0, y = 0.0, z = 0.0 },
            })
        local along, offset = bahamut.trail.project(offsetLegs, 0.5, 10.0, nil, nil, 50.0)
        near(along, 10.0, 'a real nearest leg outranks the preference')
        near(offset, 0.5, 'nearest leg offset')
    end)
end)
